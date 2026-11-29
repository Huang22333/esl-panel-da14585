#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Package a normal Peripheral build using the known-good bootloader layout."""
import argparse
import struct
import zlib
from pathlib import Path

from verify_image import BANK_OFFSETS, IMAGE_HEADER_SIZE, PRODUCT_OFFSET, REF, verify


FACTORY_SLOT = 0x2E000  # Must match PANEL_FACTORY_IMAGE_SLOT.
FACTORY_HEADER = 256


def build_image(app, template, reference, offline=None):
    out = bytearray(template)
    for offset, limit in zip(BANK_OFFSETS, (*BANK_OFFSETS[1:], PRODUCT_OFFSET), strict=True):
        start = offset + IMAGE_HEADER_SIZE
        if not 192 <= len(app) <= limit - start:
            raise ValueError(f'Application does not fit bank at {offset:#x}')
        struct.pack_into('<II', out, offset + 4, len(app), zlib.crc32(app))
        out[start:limit] = app + b'\xff' * (limit - start - len(app))
    if offline is not None:
        if (len(offline) != 38444 or offline[:8] != struct.pack('<4sHH', b'ELI1', 320, 240)
                or zlib.crc32(offline[12:]) != struct.unpack_from('<I', offline, 8)[0]):
            raise ValueError('Invalid 320x240 ELI1 offline asset')
        start = FACTORY_SLOT + FACTORY_HEADER
        end = start + len(offline)
        if not (BANK_OFFSETS[-1] + IMAGE_HEADER_SIZE + len(app) <= FACTORY_SLOT < end <= PRODUCT_OFFSET):
            raise ValueError('Factory asset overlaps the application or product header')
        header = struct.pack('<4sHHII', b'ESR1', 1, len(offline), 1, zlib.crc32(offline))
        out[FACTORY_SLOT:FACTORY_SLOT + 20] = header + struct.pack('<I', zlib.crc32(header))
        out[start:end] = offline
    verify(out, app, reference)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('app', type=Path, help='Peripheral esl.bin (legacy, controls or rectangle build)')
    parser.add_argument('--offline', type=Path, help='factory ELI1 asset, for the rectangle build')
    parser.add_argument('--output', type=Path, help='output IMG path (default: full.img beside app)')
    args = parser.parse_args()
    root = Path(__file__).resolve().parent
    app_path = args.app.resolve(strict=True)
    rect_path = root / 'build-peripheral-rect-win'
    if app_path.parent not in (root / 'build-peripheral-win', root / 'build-peripheral-controls-win', rect_path,
                               root / 'build-peripheral-rgb-win') or app_path.name != 'esl.bin':
        parser.error('expected esl.bin from a supported Peripheral build')
    if args.offline and app_path.parent not in (rect_path, root / 'build-peripheral-rgb-win'):
        parser.error('--offline requires the rectangle or RGB565 build')
    template_path = root / 'build-central-tile' / 'full.img'
    template = template_path.read_bytes()
    ref = REF.read_bytes()
    verify(template, template_path.with_name('esl.bin').read_bytes(), ref)
    out = build_image(app_path.read_bytes(), template, ref, args.offline.read_bytes() if args.offline else None)
    output = args.output or app_path.with_name('full.img')
    output.write_bytes(out)
    print(f'{output}: {len(out)} bytes, verified; no hardware operation performed')


if __name__ == '__main__':
    main()
