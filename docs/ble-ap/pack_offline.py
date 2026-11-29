#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Convert an image to the ESL 320x240 indexed offline asset format."""
import argparse
import struct
import zlib
from pathlib import Path

MAGIC = b'ELI1'
WIDTH, HEIGHT = 320, 240
HEADER = struct.Struct('<4sHHI')
PAYLOAD_SIZE = 32 + WIDTH * HEIGHT // 2


def rgb565(rgb):
    r, g, b = rgb
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def pack(image):
    from PIL import Image, ImageOps

    image = ImageOps.fit(ImageOps.exif_transpose(image).convert('RGB'), (WIDTH, HEIGHT),
                         method=Image.Resampling.LANCZOS)
    indexed = image.quantize(colors=16, method=Image.Quantize.MEDIANCUT)
    palette = indexed.getpalette()[:48]
    palette += [0] * (48 - len(palette))
    pixels = indexed.tobytes()
    payload = b''.join(struct.pack('>H', rgb565(palette[i:i + 3])) for i in range(0, 48, 3))
    payload += bytes((h << 4) | l for h, l in zip(pixels[::2], pixels[1::2], strict=True))
    return HEADER.pack(MAGIC, WIDTH, HEIGHT, zlib.crc32(payload)) + payload


def validate(asset):
    if len(asset) != HEADER.size + PAYLOAD_SIZE:
        raise ValueError('Wrong offline asset size')
    magic, width, height, crc = HEADER.unpack_from(asset)
    if (magic, width, height) != (MAGIC, WIDTH, HEIGHT):
        raise ValueError('Wrong offline asset header')
    payload = asset[HEADER.size:]
    if zlib.crc32(payload) != crc:
        raise ValueError('Wrong offline asset CRC')
    return payload


def main():
    from PIL import Image

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    with Image.open(args.image) as image:
        asset = pack(image)
    validate(asset)
    args.output.write_bytes(asset)
    print(f'{len(asset)} bytes')


if __name__ == '__main__':
    main()
