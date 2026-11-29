# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Bounded sliding window for the v1 tile protocol (no firmware changes)."""
import asyncio
import struct
import time
from dataclasses import dataclass

from tile_packets import packets


@dataclass
class Stats:
    tiles: int = 0
    fragments: int = 0
    write_seconds: float = 0
    credit_wait: float = 0
    fallback_reads: int = 0


class TileStream:
    def __init__(self, board_id):
        self.board_id = board_id
        self.pending = {}
        self.error = None
        self.next_tx = 1

    def on_ack(self, _, value):
        ack = bytes(value)
        if len(ack) != 12 or ack[0] != 1 or ack[2:8] != self.board_id:
            return
        key = struct.unpack_from('<HH', ack, 8)
        future = self.pending.get(key)
        if future is not None and not future.done():
            if ack[1] != 1:
                self.error = f'Panel rejected tile {key[1]}: {ack.hex()}'
            future.set_result(ack)

    async def send(self, payloads, write, read, *, mtu, window, notify, timeout, progress):
        stats = Stats()
        loop = asyncio.get_running_loop()

        def check_error():
            if self.error:
                raise SystemExit(self.error)

        def confirm(key, ack):
            expected = b'\x01\x01' + self.board_id + struct.pack('<HH', *key)
            if ack != expected:
                raise SystemExit(f'Panel did not confirm tile {key[1]}: {ack.hex()}')
            stats.tiles += 1
            progress(stats.tiles, key[1])

        async def retire(key, *, final=False):
            future = self.pending[key]
            started = time.monotonic()
            done, _ = await asyncio.wait((future,), timeout=min(1.0, timeout))
            check_error()
            if done:
                ack = future.result()
            elif final:
                # Readback describes only the last tile, never a hole in the stream.
                stats.fallback_reads += 1
                ack = bytes(await read())
            else:
                raise SystemExit(f'No acknowledgment for tile {key[1]}; transfer stopped')
            confirm(key, ack)
            del self.pending[key]
            stats.credit_wait += time.monotonic() - started

        try:
            for index, _, pixels in payloads:
                check_error()
                if len(self.pending) >= window:
                    await retire(next(iter(self.pending)), final=window == 1)
                key = (self.next_tx, index)
                self.next_tx = self.next_tx % 65535 + 1
                if notify:
                    self.pending[key] = loop.create_future()
                started = time.monotonic()
                # Never interleave fragments: the board holds one reassembly buffer.
                for data in packets(index, key[0], pixels, mtu):
                    check_error()
                    await write(data)
                    stats.fragments += 1
                stats.write_seconds += time.monotonic() - started
                if not notify:
                    started = time.monotonic()
                    confirm(key, bytes(await read()))
                    stats.credit_wait += time.monotonic() - started
            while self.pending:
                await retire(next(iter(self.pending)), final=len(self.pending) == 1)
            return stats
        finally:
            for future in self.pending.values():
                future.cancel()
            self.pending.clear()
