#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Emit v1 tile packet hex for a four-corner or full-screen Windows demo."""

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "fwB"))
from tile_packets import packets


# Native test image corners are Y/G above B/W. Viewing that image rotated
# 90 degrees counterclockwise yields G/W above Y/B without changing MADCTL.
CORNERS = (
    (14, "top-left-green", 0x07E0),
    (299, "top-right-white", 0xFFFF),
    (0, "bottom-left-yellow", 0xFFE0),
    (285, "bottom-right-blue", 0x001F),
)


BARS = (0xFFFF, 0xFFE0, 0x07FF, 0x07E0, 0xF81F, 0xF800, 0x001F, 0x0000)


def chart_pixel(x, y):
    """Landscape 320x240: color bars, grayscale, and RGB channel comparisons."""
    if x in (0, 319) or y in (0, 239):
        return 0xFFFF
    if y < 144:
        return BARS[x // 40]
    if y < 148 or 184 <= y < 188:
        return 0x2104
    if y < 184:
        step = x // 20
        level = (step * 31 + 7) // 15
        green = (step * 63 + 7) // 15
        return (level << 11) | (green << 5) | level
    # Direct comparison: pure red, green, blue, then cyan.
    return (0xF800, 0x07E0, 0x001F, 0x07FF)[x // 80]


def chart_tiles():
    for index in range(300):
        tx, ty = index % 15, index // 15
        pixels = b''.join(struct.pack('>H', chart_pixel(ty * 16 + row, 239 - (tx * 16 + col)))
                          for row in range(16) for col in range(16))
        yield index, 'chart', pixels


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mtu", type=int, required=True)
    parser.add_argument('--chart', action='store_true', help='send the full-screen diagnostic chart')
    args = parser.parse_args()
    if not 23 <= args.mtu <= 247:
        parser.error("MTU must be 23..247")
    tiles = chart_tiles() if args.chart else (
        (index, label, struct.pack('>H', color) * 256) for index, label, color in CORNERS
    )
    for transfer_id, (index, label, pixels) in enumerate(tiles, start=1):
        print(f"tile {index} {label}")
        for value in packets(index, transfer_id, pixels, args.mtu):
            print(value.hex())


if __name__ == "__main__":
    main()
