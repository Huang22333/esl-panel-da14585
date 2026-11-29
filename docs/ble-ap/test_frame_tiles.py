# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Test RGB565 geometry and delta generation without BLE hardware."""
import tempfile
import unittest
from pathlib import Path

from frame_tiles import FRAME_BYTES, changed_tiles, native_tiles


class FrameTilesTests(unittest.TestCase):
    def test_rotation_and_dirty_tile(self):
        first = bytes(FRAME_BYTES)
        second = bytearray(first)
        x, y = 37, 191
        offset = (y * 320 + x) * 2
        second[offset:offset + 2] = b'\xf8\x00'
        nx, ny = 239 - y, x
        tile_index = (ny // 16) * 15 + nx // 16
        tile_offset = ((ny % 16) * 16 + nx % 16) * 2
        with tempfile.TemporaryDirectory() as folder:
            path_a, path_b = [Path(folder) / name for name in ('a.rgb565', 'b.rgb565')]
            path_a.write_bytes(first)
            path_b.write_bytes(second)
            got = list(changed_tiles([path_a, path_a, path_b, path_b, path_a]))
        self.assertEqual([i for i, _, _ in got], [*range(300), tile_index, tile_index])
        self.assertEqual(got[-2][2][tile_offset:tile_offset + 2], b'\xf8\x00')
        self.assertEqual(got[-1][2], bytes(512))

    def test_rejects_short_and_oversized_frames(self):
        for size in (0, FRAME_BYTES - 1, FRAME_BYTES + 1):
            with self.subTest(size=size), self.assertRaises(ValueError):
                list(native_tiles(bytes(size)))


if __name__ == '__main__':
    unittest.main()
