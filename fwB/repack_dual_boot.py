#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Verify the shipped image, or replace both application banks without hardware I/O."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
import zlib

from pack_peripheral_image import build_image
from verify_image import verify

ROOT = Path(__file__).resolve().parents[1] / 'release/esl-panel-dual-boot-20261129'
RELEASE_SHA256 = '5de9f300befb9a750a508d79761240d91b032f86eb7150b38669f9c2dc3601a4'
FIRMWARE_LEN = 0x38018


def require(condition, message):
    if not condition:
        raise ValueError(message)


def validate_assets(blob):
    require(len(blob) == 0x74000, 'Unexpected Flash image size')
    splash = None
    for at in (0x2E000, 0x6A000):
        magic, kind, size, gen, data_crc, header_crc = struct.unpack_from('<4sHHIII', blob, at)
        require((magic, kind, size) == (b'ESR1', 1, 38444) and gen > 0, f'Invalid ESR1 at {at:#x}')
        asset = blob[at+256:at+256+size]
        require(zlib.crc32(blob[at:at+16]) == header_crc and zlib.crc32(asset) == data_crc,
                f'Invalid ESR1 CRC at {at:#x}')
        require(struct.unpack_from('<4sHHI', asset) == (b'ELI1', 320, 240, zlib.crc32(asset[12:])),
                f'Invalid ELI1 at {at:#x}')
        if at == 0x2E000:
            splash = asset
    at = 0x40000
    magic, size, data_crc, header_crc = struct.unpack_from('<4sIII', blob, at)
    require((magic, size) == (b'R565', 153600), 'Invalid R565 record')
    require(zlib.crc32(blob[at:at+12]) == header_crc and
            zlib.crc32(blob[at+256:at+256+size]) == data_crc, 'Invalid R565 CRC')
    return splash


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--app', type=Path, help='normal RGB565 esl.bin; not a diagnostics/helper build')
    p.add_argument('--output', type=Path, help='new complete .img; will not overwrite')
    a = p.parse_args()
    if bool(a.app) != bool(a.output):
        p.error('--app and --output must be supplied together')
    image = (ROOT / 'complete-0x00000.img').read_bytes()
    require(sha256(image).hexdigest() == RELEASE_SHA256, 'Unexpected release SHA-256')
    firmware = image[:FIRMWARE_LEN]
    splash = validate_assets(image)
    released_app = (ROOT / 'esl.bin').read_bytes()
    verify(firmware, released_app, firmware)
    if not a.app:
        print(f'Release verified: {len(image)} bytes, SHA-256 {RELEASE_SHA256}')
        return
    app = a.app.read_bytes()
    rebuilt = build_image(app, firmware, firmware, splash) + image[FIRMWARE_LEN:]
    validate_assets(rebuilt)
    with a.output.open('xb') as f:
        f.write(rebuilt)
    print(f'{a.output}: {len(rebuilt)} bytes, SHA-256 {sha256(rebuilt).hexdigest()}')


if __name__ == '__main__':
    main()
