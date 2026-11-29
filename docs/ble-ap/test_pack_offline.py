# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Offline asset format regression tests."""
import struct
import unittest

from PIL import Image
from pack_offline import HEADER, pack, validate


class OfflineAssetTest(unittest.TestCase):
    def test_solid_color_and_dimensions(self):
        asset = pack(Image.new('RGB', (640, 480), (0, 255, 0)))
        self.assertEqual(len(asset), 38444)
        payload = validate(asset)
        index = payload[32] >> 4
        self.assertEqual(struct.unpack_from('>H', payload, index * 2)[0], 0x07E0)
        self.assertEqual(payload[32:], bytes([(index << 4) | index]) * 38400)

    def test_malformed_assets(self):
        asset = pack(Image.new('RGB', (320, 240)))
        for pos in (0, 4, 6, 8, HEADER.size, len(asset) - 1):
            corrupt = bytearray(asset)
            corrupt[pos] ^= 1
            with self.subTest(pos=pos), self.assertRaises(ValueError):
                validate(corrupt)
        with self.assertRaises(ValueError):
            validate(asset[:-1])


if __name__ == '__main__':
    unittest.main()
