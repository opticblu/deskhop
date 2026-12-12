#!/usr/bin/env python3
"""Verify a DeskHop RP2040 UF2 before publishing or flashing it."""

import argparse
import base64
import re
import struct
import zlib
from pathlib import Path

# src/include/flash.h, misc/memory_map.ld and pico-sdk/.../boot/uf2.h
BLOCKS = 1024
PAGE_SIZE = 256
DISK_START = 188 * 1024
METADATA = 252 * 1024


def read_uf2(path):
    data = path.read_bytes()
    if len(data) != BLOCKS * 512:
        raise SystemExit(f"{path}: expected {BLOCKS} UF2 blocks")

    image = bytearray()
    for i in range(BLOCKS):
        block = data[i * 512:(i + 1) * 512]
        expected = (0x0A324655, 0x9E5D5157, 0x2000, 0x10000000 + i * PAGE_SIZE,
                    PAGE_SIZE, i, BLOCKS, 0xE48BFF56)
        end_magic, = struct.unpack_from("<I", block, 508)
        if struct.unpack_from("<8I", block) != expected or end_magic != 0x0AB16F30:
            raise SystemExit(f"{path}: invalid RP2040 UF2 block {i}")
        image.extend(block[32:32 + PAGE_SIZE])
    return image


def unpack_html(page):
    # Different zlib versions can encode the same rendered HTML differently.
    payload = re.search(rb"atob\('([^']+)'\)", page)
    if not payload:
        raise SystemExit("Missing packed WebHID configuration page")
    return page[:payload.start()], zlib.decompress(base64.b64decode(payload[1]), -15), page[payload.end():]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("uf2", type=Path)
    parser.add_argument("--bin", type=Path, help="compare every byte with this post-link binary")
    parser.add_argument("--disk", type=Path, help="check the embedded 64 KiB disk image")
    parser.add_argument("--html", type=Path, help="compare against a freshly rendered config.htm")
    parser.add_argument("--version", type=int, help="expected numeric DeskHop firmware version")
    args = parser.parse_args()

    image = read_uf2(args.uf2)
    magic, version, crc = struct.unpack_from("<IHI", image, METADATA)
    if magic != 0xF00D or not version or (args.version is not None and version != args.version):
        raise SystemExit(f"{args.uf2}: invalid firmware metadata, magic={magic:#x}, version={version}")
    if crc != zlib.crc32(image[:METADATA]):
        raise SystemExit(f"{args.uf2}: firmware CRC32 mismatch")
    if args.bin and image != args.bin.read_bytes():
        raise SystemExit(f"{args.uf2}: binary mismatch")
    disk = image[DISK_START:METADATA]
    if args.disk and disk != args.disk.read_bytes():
        raise SystemExit(f"{args.uf2}: disk image mismatch")
    if args.html:
        page = re.search(rb"<!DOCTYPE html>.*?</html>", disk, re.DOTALL)
        if not page or unpack_html(page[0]) != unpack_html(args.html.read_bytes()):
            raise SystemExit(f"{args.uf2}: embedded config.htm differs from the rendered web UI")
    print(f"{args.uf2}: {BLOCKS} blocks, version {version}, CRC32 {crc:08x} OK")


if __name__ == "__main__":
    main()
