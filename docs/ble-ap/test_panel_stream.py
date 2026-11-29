# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
import asyncio
import struct
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'fwB'))
from panel_stream import TileStream


class StreamTest(unittest.IsolatedAsyncioTestCase):
    async def run_stream(self, missing=(), rejected=(), window=3):
        board = b'ABCDEF'
        stream = TileStream(board)
        sent, confirmed, reads, inflight = [], [], [], []
        loop = asyncio.get_running_loop()
        self.sent, self.confirmed, self.reads, self.stream = sent, confirmed, reads, stream

        def ack(key):
            return bytes((1, 2 if key[1] in rejected else 1)) + board + struct.pack('<HH', *key)

        async def write(data):
            _, index, tx, offset = struct.unpack_from('<BHHH', data)
            if offset == 0:
                sent.append((tx, index))
                inflight.append(len(stream.pending))
            if offset + len(data) - 10 == 512 and index not in missing:
                loop.call_soon(stream.on_ack, None, ack((tx, index)))
            await asyncio.sleep(0)

        async def read():
            reads.append(sent[-1])
            return ack(sent[-1])

        payloads = ((i, '', bytes(512)) for i in range(7))
        real_wait = asyncio.wait

        async def quick_wait(fs, *, timeout):
            return await real_wait(fs, timeout=0.01)

        with patch('panel_stream.asyncio.wait', quick_wait):
            stats = await stream.send(payloads, write, read, mtu=247, window=window, notify=True,
                                      timeout=1, progress=lambda n, i: confirmed.append(i))
        self.assertLessEqual(max(inflight), window)
        self.assertEqual(confirmed, list(range(7)))
        self.assertEqual((stats.tiles, stats.fragments), (7, 21))
        self.assertFalse(stream.pending)
        return stats

    async def test_pipeline(self):
        self.assertEqual((await self.run_stream()).fallback_reads, 0)

    async def test_last_tile_readback(self):
        self.assertEqual((await self.run_stream(missing=(6,))).fallback_reads, 1)

    async def test_missing_earlier_ack_stops_new_tiles(self):
        with self.assertRaisesRegex(SystemExit, 'No acknowledgment for tile 0'):
            await self.run_stream(missing=(0,))
        self.assertEqual(len(self.sent), 3)
        self.assertFalse(self.reads or self.stream.pending)

    async def test_rejected_tile_stops_transfer(self):
        with self.assertRaisesRegex(SystemExit, 'Panel rejected tile 1'):
            await self.run_stream(rejected=(1,))
        self.assertEqual(len(self.sent), 2)
        self.assertFalse(self.stream.pending)
