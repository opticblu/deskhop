# MX Master 3S on DeskHop

This experimental branch adds thumb gestures for a Logitech MX Master 3S on a
Logi Bolt receiver. It uses the existing operating system selection for each
output. A direct Bluetooth connection bypasses DeskHop.

## Pick an image

Download the verified archive from the Build job for the desired commit and
check it with `shasum -a 256 -c SHA256SUMS` from the extracted directory.

| File prefix | Contents |
| --- | --- |
| `deskhop-mx-master-3s-` | Split HID interfaces, running CRC display fix and Bolt thumb gestures |
| `deskhop-split-hid-` | Same USB interfaces and CRC display fix, no Logitech code |
| `deskhop-stock-` | Unmodified upstream source at `7c1e7b2171849115a1e2062cd810a8de6c370083` |

## Upgrade from standard v0.80 or MX v0.81

Use **one universal** `deskhop-mx-master-3s-v0.82-*.uf2` for either board.
Keep both connected and powered. Press Left Ctrl + Right Shift + C + O, then
copy that file once to the DESKHOP drive. Leave both boards powered while the
first reboots and the other copies the newer firmware. Wait for normal input
to return before checking both outputs in the web config for v0.82 and the
same running firmware checksum.

This fork uses v0.82 (182 internally) for the MX build. The stock and
split-HID comparison images remain v0.80 (180). A peer only pulls a strictly
newer version, and the receiving firmware must allow cross-board updates.
Equal-version rebuilds do not propagate. Use the
[BOOTSEL method](README.md#upgrading-firmware) for individual boards if needed.

**Rollback to v0.81 or v0.80** requires loading the older image onto each Pico. Keep
the other board disconnected while flashing each one so a running v0.82 peer
cannot immediately reinstall itself. Reconnect the pair after both are on
the same version. Power-cycle the mouse to clear temporary button diversion.
These builds keep the upstream config format.

## Set up gestures

1. Use the mouse channel paired to the Bolt receiver plugged into DeskHop.
   With port enforcement enabled, use the mouse port.
2. In the existing web config, set the appropriate OS for each output and
   save. Leave gaming mode off for gestures. Allow a few seconds for discovery.
3. On a Mac, check the Mission Control shortcuts for Control + arrow keys.
   Create two Spaces to test left and right. With Karabiner-Elements, remap
   only the keyboard. Leave the two mouse interfaces alone.

| Thumb action | macOS | Windows |
| --- | --- | --- |
| Tap | Mission Control | Task View |
| Hold and drag left | Reveal the Space on the right (Control + Right) | Previous desktop |
| Hold and drag right | Reveal the Space on the left (Control + Left) | Next desktop |
| Hold and move up | App Exposé | Show desktop |
| Hold and move down | Mission Control | Start |

The firmware sends keyboard shortcuts for these actions. There is no trackpad
animation driven by swipe distance or per-app Options+ profile. The thumb wheel
stays horizontal scroll. Middle click, back, forward and the wheel-mode button
retain their existing behavior. Apps decide how to use standard mouse buttons.
No monitor geometry, acceleration or crossing thresholds change.

## Test on hardware

- Check typing, modifiers, middle drag, side buttons, both wheels and the
  wheel-mode button before testing gestures. Repeat on the other output.
- Try a tap, each direction, then a long hold. Expect at most one shortcut
  per press. Ordinary mouse motion should resume on release. Test a swipe
  near a screen edge. It should leave the active output unchanged.
- Test a keyboard output switch during a hold, then release the thumb.
  No shortcut should fire on the new output. Check that Control is up.
- Switch the mouse to a different wireless channel and back. Try sleep/wake
  and a receiver replug, then repeat a tap and swipe.
- If normal input works but gestures fail, check the mouse channel, output OS,
  both boards' **Running FW checksum**, and host shortcuts. Compare with
  `split-hid` to isolate receiver code, then `stock` to isolate USB changes.

## Implementation and limits

The receiver code adapts the control-transfer approach in
[upstream #380](https://github.com/hrvach/deskhop/pull/380). The USB layout
comes from [#381](https://github.com/hrvach/deskhop/pull/381). The Bolt driver
accepts one receiver (046d:c548) per board. It discovers a paired slot and
the HID++ feature indices, checks the model ID, then requests temporary
diversion of only control 0x00c3 with raw XY. It ignores the
[first raw sample](https://github.com/pwr-Solaar/Solaar/issues/1662).
Unknown models receive no button remapping. The first matching online 3S
wins. Ordinary pointer suppression during a hold is receiver-wide, so use
one pointing device on that receiver.

The destination board generates both key edges from one action. A busy
keyboard, drag, configuration mode, gaming mode, unsupported OS or full queue
can suppress shortcuts. A button or scroll event cancels gesture recognition.
When switching to an unsupported OS, gaming mode or config mode, DeskHop
requests that the mouse release thumb diversion. Allow time for the receiver
to acknowledge the change. An unsupported model ID or missing acknowledgement
leaves gestures unavailable. Hardware validation is pending.

## Development

Edit [mx_profile.h](src/include/mx_profile.h) for build-time bindings and
sensitivity. The initial settings use 80 raw counts, 24 counts of tap jitter,
450 ms for taps and a 2.5 s hold timeout. Tune for your DPI. No new flash
settings or persistent mouse remappings are required.

```sh
bash tests/run.sh
cmake -S . -B build -DDH_MX_MASTER_3S=ON
cmake --build build
python3 misc/verify_uf2.py build/deskhop.uf2 --bin build/deskhop.bin --disk disk/disk.img --html webconfig/config.htm --version 182
```

Set `-DDH_MX_MASTER_3S=OFF` for the split-HID build. Tests replay synthetic
reports, including timeouts, slot selection, gestures, keyboard state and
inter-board routing. They do not exercise a physical USB bus. The Actions
workflow verifies the committed disk against freshly rendered HTML, so
regenerate the disk if you change the UI.
