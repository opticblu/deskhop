/*
 * DeskHop, GPL-3.0-only.
 * Based on the control SET_REPORT approach in hrvach/deskhop#380.
 * HID++ feature IDs / layouts: Solaar, lib/logitech_receiver/hidpp20.py
 * (get_ids, ReprogrammableKeyV4) and base_usb.py (Bolt).
 */
#ifndef MX_RECEIVER_TEST
#include "main.h"
#endif
#include "mx_receiver.h"
#include <string.h>

enum {
    BOLT_SLOTS = 6,
    SHORT_ID = 0x10,
    LONG_ID = 0x11,
    THUMB_CID = 0xc3,
    REPLY_US = 500000,
    RETRY_US = 10000,
    RESCAN_US = 5000000,
    IDLE_US = 30000000,
};

typedef enum { FIND_INFO, READ_INFO, FIND_CONTROLS, DIVERT, READY } phase_t;

/* One Bolt receiver and the first online MX Master 3S on this board. */
static struct {
    uint8_t addr, instance, slot, feature;
    uint8_t swid;
    phase_t phase;
    bool busy;       /* TinyUSB owns tx until SET_REPORT completion. */
    bool waiting;    /* The separate interrupt reply may arrive before completion. */
    bool pressed, skip_first_xy, diverted, sleeping;
    uint64_t due, last_input;
    uint8_t tx[20];
} mx;

/* A separate short-report interface may carry connection changes or errors. */
static uint8_t short_addr, short_instance;

static void probe(uint8_t slot, uint64_t delay) {
    mx_gesture_cancel();
    mx.pressed = false;
    mx.sleeping = false;
    mx.diverted = false;
    mx.waiting = false;
    mx.slot = slot;
    mx.phase = FIND_INFO;
    mx.due = time_us_64() + delay;
}

static void next_slot(void) {
    if (mx.slot == BOLT_SLOTS)
        probe(1, RESCAN_US);
    else
        probe(mx.slot + 1, RETRY_US);
}

void mx_receiver_mount(uint8_t addr, uint8_t instance, const uint8_t *desc, uint16_t len) {
    uint16_t vid, pid;
    if ((mx.addr && mx.addr != addr) || !addr || !desc || len < 3 || !tuh_vid_pid_get(addr, &vid, &pid) ||
        vid != 0x046d || pid != 0xc548)
        return;

    /* Bolt vendor usage page FF00, short / long HID++ report IDs 10 / 11. */
    if (desc[0] != 0x06 || desc[1] != 0 || desc[2] != 0xff)
        return;
    for (uint16_t i = 3; i + 1 < len; i++) {
        if (desc[i] != 0x85)
            continue;
        if (desc[i + 1] == SHORT_ID) {
            short_addr = addr;
            short_instance = instance;
        } else if (desc[i + 1] == LONG_ID && !mx.addr) {
            mx.addr = addr;
            mx.instance = instance;
            probe(1, 100000); /* Give USB enumeration priority. */
        }
    }
}

void mx_receiver_unmount(uint8_t addr, uint8_t instance) {
    if (short_addr == addr && instance == short_instance)
        short_addr = 0;
    if (mx.addr && addr == mx.addr && instance == mx.instance) {
        mx_gesture_cancel();
        memset(&mx, 0, sizeof(mx));
    }
}

void tuh_hid_set_report_complete_cb(uint8_t addr, uint8_t instance, uint8_t report_id,
                                    uint8_t report_type, uint16_t len) {
    if (!mx.busy || addr != mx.addr || instance != mx.instance ||
        report_id != LONG_ID || report_type != HID_REPORT_TYPE_OUTPUT)
        return;
    mx.busy = false;
    if (len != sizeof(mx.tx) && mx.waiting) {
        mx.waiting = false;
        mx.due = time_us_64() + 100000;
    }
}

void mx_receiver_task(void) {
    if (!mx.addr || mx.busy || mx.sleeping)
        return;
    if (mx.phase == READY) {
        if (mx.diverted == mx_gesture_profile_active())
            return;
        /* Recheck identity before changing the control on an output/mode change. */
        probe(mx.slot, 0);
    }
    if (time_us_64() < mx.due)
        return;
    if (mx.waiting) {
        next_slot(); /* Timed out. Revisit this slot on the next scan. */
        return;
    }

    uint8_t *tx = mx.tx;
    memset(tx, 0, sizeof(mx.tx));
    tx[0] = LONG_ID;
    tx[1] = mx.slot;
    /* Rotate the software ID so delayed ROOT replies can't match another lookup. */
    mx.swid = (mx.swid + 1) & 7;
    tx[3] = 8 | mx.swid;
    switch (mx.phase) {
        case FIND_INFO:
            tx[5] = 0x03; /* ROOT.getFeature(DEVICE_FW_VERSION = 0003) */
            break;
        case READ_INFO:
            tx[2] = mx.feature; /* getDeviceInfo */
            break;
        case FIND_CONTROLS:
            tx[4] = 0x1b; /* ROOT.getFeature(REPROG_CONTROLS_V4 = 1b04) */
            tx[5] = 0x04;
            break;
        case DIVERT:
            tx[2] = mx.feature;
            tx[3] |= 0x30; /* setCidReporting */
            tx[5] = THUMB_CID;
            /* Both valid bits. Clear temporary diversion and raw XY together
               when the active output no longer uses gestures. */
            tx[6] = mx_gesture_profile_active() ? 0x33 : 0x22;
            break;
        case READY:
            return;
    }

    mx.busy = mx.waiting = true;
    mx.due = time_us_64() + REPLY_US;
    if (!tuh_hid_set_report(mx.addr, mx.instance, LONG_ID, HID_REPORT_TYPE_OUTPUT,
                            tx, sizeof(mx.tx))) {
        mx.busy = mx.waiting = false;
        mx.due = time_us_64() + RETRY_US;
    }
}

/* MX Master 3S and 3S for Business, including newer receiver IDs.
 * https://openlogi.org/hidpp/model-ids */
static bool is_master_3s(const uint8_t *model) {
    for (unsigned i = 0; i < 6; i += 2) {
        uint16_t pid = ((uint16_t)model[i] << 8) | model[i + 1];
        if (pid == 0xb034 || pid == 0xb043 || pid == 0xb035 || pid == 0xb044)
            return true;
    }
    return false;
}

static void handle_reply(const uint8_t *r, uint16_t len) {
    mx.waiting = false;
    mx.due = time_us_64();
    switch (mx.phase) {
        case FIND_INFO:
        case FIND_CONTROLS:
            if (!r[4]) {
                next_slot();
                return;
            }
            mx.feature = r[4];
            mx.phase = mx.phase == FIND_INFO ? READ_INFO : DIVERT;
            break;
        case READ_INFO:
            /* Model ID begins at payload[7]. Ignore unit ID and unknown models. */
            if (len < 17 || !is_master_3s(r + 11)) {
                next_slot();
                return;
            }
            mx.phase = FIND_CONTROLS;
            break;
        case DIVERT:
            if (r[4] || r[5] != THUMB_CID || (r[6] & 0x11) != (mx.tx[6] & 0x11)) {
                next_slot();
                return;
            }
            mx.diverted = (r[6] & 1) != 0;
            mx.phase = READY;
            mx.last_input = time_us_64();
            break;
        case READY:
            break;
    }
}

/* Only ordinary pointer input counts as mouse activity on a shared receiver.
   A paired keyboard must not mask a mouse sleep / wake without notification. */
void mx_receiver_mouse_input(uint8_t addr) {
    if (!mx.addr || addr != mx.addr || (!mx.sleeping && mx.phase != READY))
        return;
    uint64_t now = time_us_64();
    if (mx.sleeping || now - mx.last_input > IDLE_US)
        probe(mx.slot, 0);
    mx.last_input = now;
}

bool mx_receiver_report(uint8_t addr, uint8_t instance, const uint8_t *r, uint16_t len) {
    if (!mx.addr || addr != mx.addr)
        return false;
    bool short_interface = addr == short_addr && instance == short_instance;
    if (instance != mx.instance && !short_interface)
        return false;

    if (!r || !((instance == mx.instance && len == 20 && r[0] == LONG_ID) ||
                (len == 7 && r[0] == SHORT_ID)))
        return false;
    /* A link-down event on the known mouse suspends polling until activity.
       A slot that wakes mid-scan still needs a full model check. */
    if (r[2] == 0x41 && r[3] == 0x10 && r[1] && r[1] <= BOLT_SLOTS) {
        if (r[4] & 0x40) {
            if (r[1] == mx.slot && mx.phase == READY) {
                probe(mx.slot, 0);
                mx.sleeping = true;
            }
        } else if (r[1] == mx.slot || mx.phase != READY) {
            probe(r[1], 100000);
        }
        return true;
    }
    if (r[1] != mx.slot)
        return true;
    if (mx.phase == READY && mx.diverted && r[2] == mx.feature && r[3] == 0 && len == 20) {
        /* Diverted button events list the up-to-four currently held CIDs. */
        bool pressed = false;
        for (unsigned i = 4; i < 12; i += 2)
            pressed |= r[i] == 0 && r[i + 1] == THUMB_CID;
        mx.last_input = time_us_64();
        if (pressed != mx.pressed) {
            mx.pressed = pressed;
            mx.skip_first_xy = pressed;
            mx_gesture_button(mx.addr, pressed);
        }
    } else if (mx.phase == READY && mx.pressed && r[2] == mx.feature && r[3] == 0x10 && len == 20) {
        /* The first sample can include a large position jump from before the press. */
        mx.last_input = time_us_64();
        if (mx.skip_first_xy) {
            mx.skip_first_xy = false;
            return true;
        }
        int16_t dx = (int16_t)(((uint16_t)r[4] << 8) | r[5]);
        int16_t dy = (int16_t)(((uint16_t)r[6] << 8) | r[7]);
        mx_gesture_raw(mx.addr, dx, dy);
    } else if (mx.waiting) {
        if ((r[2] == 0x8f || r[2] == 0xff) && r[3] == mx.tx[2] && r[4] == mx.tx[3])
            next_slot(); /* HID++ 1.0 / 2.0 error, e.g. an empty slot. */
        else if (r[2] == mx.tx[2] && r[3] == mx.tx[3])
            handle_reply(r, len);
    }
    return true;
}
