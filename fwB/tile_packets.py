#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Encode one native-order 16x16 RGB565 tile for the ESL GATT test service."""

import argparse
import binascii
import struct
from pathlib import Path

SERVICE_UUID = "8d31a865-ea91-456f-92a3-97e2db490001"
TILE_UUID = "8d31a865-ea91-456f-92a3-97e2db490002"
TILE_BYTES = 512
HEADER = struct.Struct("<BHHHHB")


def packets(index: int, transfer_id: int, pixels: bytes, mtu: int = 23):
    """Yield each characteristic value, in order, with no ATT headers."""
    if not 0 <= index < 300:
        raise ValueError("tile index must be 0..299")
    if not 1 <= transfer_id <= 65535:
        raise ValueError("transfer ID must be 1..65535")
    if len(pixels) != TILE_BYTES:
        raise ValueError("tile must be exactly 512 RGB565 big-endian bytes")
    if not 23 <= mtu <= 247:
        raise ValueError("MTU must be 23..247")
    crc = binascii.crc_hqx(pixels, 0xFFFF)
    chunk_size = mtu - 3 - HEADER.size
    for offset in range(0, TILE_BYTES, chunk_size):
        yield HEADER.pack(0xA1, index, transfer_id, offset, crc, 0) + pixels[offset:offset + chunk_size]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("index", type=int)
    parser.add_argument("--id", type=int, default=1)
    parser.add_argument("--mtu", type=int, default=23)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--pixels", type=Path, help="512-byte file in native row order")
    source.add_argument("--color", type=lambda value: int(value, 0), help="solid RGB565 color")
    args = parser.parse_args()
    try:
        data = args.pixels.read_bytes() if args.pixels else struct.pack(">H", args.color) * 256
        for packet in packets(args.index, args.id, data, args.mtu):
            print(packet.hex())
    except (OSError, ValueError, struct.error) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
