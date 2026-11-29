# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Show four synthetic metrics and measure A0/A5/A2/A4 against identical A2 pixels."""
import argparse
import asyncio
from collections import Counter
import math
import statistics
import struct
import time

from bench_indexed4 import panel_id, winrt_parameters
from panel_image_demo import packets, raw_region
from panel_load_overlay import GLYPHS, dashboard_values
from panel_rect_demo import RECT_UUID, SERVICE_UUID, STATUS_UUID
from rect_indexed4 import checked_panel_status, indexed4_capacity, indexed4_payload

BG, CARD, BORDER, MUTED, WHITE = 0x08A3, 0x1106, 0x232E, 0x9514, 0xEF9F
COLORS = (0x3EFF, 0x6FCC, 0xFD28, 0xA4FF)
FONT = {**GLYPHS, 'Z': (31, 1, 2, 4, 8, 16, 31)}
MODES = (0xA5, 0xA0, 0xA2, 0xA4)
LABELS = ('CPU', 'GPU', 'RAM', 'NET')
ORIGINS = ((12, 54), (166, 54), (12, 142), (166, 142))


class Canvas:
    def __init__(self, w, h, color):
        self.w, self.h = w, h
        self.pixels = [color] * (w * h)

    def rect(self, x, y, w, h, color):
        assert 0 <= x <= x+w <= self.w and 0 <= y <= y+h <= self.h
        row = [color] * w
        for j in range(y, y+h):
            at = j*self.w+x
            self.pixels[at:at+w] = row

    def text(self, s, x, y, scale, color):
        for i, c in enumerate(s):
            for j, bits in enumerate(FONT[c]):
                for k in range(5):
                    if bits & (16 >> k):
                        self.rect(x+(i*6+k)*scale, y+j*scale, scale, scale, color)

    def big_endian(self):
        return struct.pack(f'>{len(self.pixels)}H', *self.pixels)

    def native_pixels(self):
        return [self.pixels[y*self.w+x] for x in range(self.w) for y in range(self.h-1, -1, -1)]


def backdrop():
    c = Canvas(320, 240, BG)
    c.rect(0, 0, 320, 3, COLORS[0])
    c.text('NAS PANEL', 12, 13, 3, WHITE)
    c.text('BLE DISPLAY', 12, 39, 1, MUTED)
    c.text('SIM', 265, 19, 2, COLORS[1])
    for i, (x, y) in enumerate(ORIGINS):
        c.rect(x, y, 142, 76, BORDER)
        c.rect(x+1, y+1, 140, 74, CARD)
        c.rect(x+1, y+1, 3, 74, COLORS[i])
        c.text(LABELS[i], x+11, y+9, 2, WHITE)
        c.text(f'{MODES[i]:02X}', x+118, y+11, 1, COLORS[i])
        c.text('%' if i != 3 else 'MB', x+89, y+46, 1, MUTED)
    c.text('DA14585   1 HZ   LOCAL DEMO', 12, 228, 1, MUTED)
    return c


def widget(i, value):
    # High-frequency CPU fits a single ATT value. GPU is monochrome; RAM and NET
    # demonstrate multi-tone RGB565, with NET deliberately suited to LZ4.
    w, h = ((36, 24), (60, 28), (54, 34), (68, 28))[i]
    c = Canvas(w, h, CARD)
    c.text(f'{value:02d}', 1, 1, 2, COLORS[i])
    bar = value*(w-2)//100
    if i == 0:
        c.rect(1, 17, w-2, 2, BORDER)
        c.rect(1, 17, bar, 2, COLORS[i])
        c.rect(1, 21, w-2, 1, WHITE)
    elif i == 1:
        c.rect(1, 20, bar, 4, COLORS[i])
    elif i == 2:
        for j in range(w-2):
            c.rect(1+j, 18, 1, 11, (0x0802 + (j*19//w)*0x0821) if j < bar else BORDER)
        c.rect(1, 30, w-2, 1, WHITE)
    else:
        c.rect(1, 19, w-2, 7, BORDER)
        c.rect(1, 19, bar, 7, COLORS[i])
        c.rect(1, 19, bar, 1, WHITE)
    return c


def regions(values):
    """Return the same pixels in both a mixed route and the raw-only control."""
    for i, (x, y) in enumerate(ORIGINS):
        c = widget(i, values[i])
        pix = c.native_pixels()
        geometry = (240-(y+31)-c.h, x+10, c.h, c.w)
        raw = (0xA2, *geometry, 0, 0, struct.pack(f'>{len(pix)}H', *pix))
        if i == 0:
            palette = (CARD, BORDER, COLORS[i], WHITE)
            p = indexed4_payload(c.h, c.w, palette, bytes(palette.index(v) for v in pix))
            yield (0xA5, *geometry, 0, 0, p), raw, False
        elif i == 1:
            mask = bytearray((len(pix)+7)//8)
            for j, v in enumerate(pix):
                if v != CARD:
                    assert v == COLORS[i]
                    mask[j//8] |= 0x80 >> (j%8)
            yield (0xA0, *geometry, CARD, COLORS[i], bytes(mask)), raw, False
        else:
            yield raw, raw, i == 3


def stats(values):
    if not values:
        return 'n=0'
    return (f'n={len(values)} median={statistics.median(values):.1f}ms '
            f'p95={sorted(values)[math.ceil(.95*len(values))-1]:.1f}ms max={max(values):.1f}ms')


async def run(args):
    from bleak import BleakClient, BleakScanner
    device = await BleakScanner.find_device_by_filter(
        lambda d, _: d.address.casefold() == args.address.casefold(), service_uuids=[SERVICE_UUID], timeout=22)
    if device is None:
        raise RuntimeError('Panel not found advertising the matching service')
    async with BleakClient(device, timeout=12, winrt={'use_cached_services': False}) as client:
        svc = client.services.get_service(SERVICE_UUID)
        if svc is None:
            raise RuntimeError('Panel service missing')
        ch, status = (svc.get_characteristic(u) for u in (RECT_UUID, STATUS_UUID))
        if ch is None or status is None or 'read' not in ch.properties:
            raise RuntimeError('A5-capable firmware required')
        if checked_panel_status(await client.read_gatt_char(status, use_cached=False), args.id) is None:
            raise RuntimeError('Panel ID mismatch')
        if indexed4_capacity(await client.read_gatt_char(ch, use_cached=False)) < 224:
            raise RuntimeError('Indexed4 buffer too small; no pixels sent')
        pending = {}
        next_tx = 1
        counts = Counter()

        def on_ack(_, value):
            ack = checked_panel_status(value, args.id)
            if ack is not None and ack[2] == 0xFFFF:
                f = pending.get(ack[1])
                if f is not None and not f.done():
                    f.set_result((ack[0], time.perf_counter()))

        async def push(region, compress, expected=None):
            nonlocal next_tx
            tx = next_tx
            next_tx = next_tx % 65535 + 1
            values = tuple(packets(tx, region, mtu, compress))
            op = values[0][0]
            if expected is not None and op != expected:
                raise RuntimeError(f'Expected opcode {expected:02X}, got {op:02X}')
            f = pending[tx] = asyncio.get_running_loop().create_future()
            started = time.perf_counter()
            try:
                for v in values:
                    await asyncio.wait_for(client.write_gatt_char(ch, v, response=False), 5)
                    if f.done() and f.result()[0] != 1:
                        raise RuntimeError(f'Board rejected rectangle {tx} (A{op & 15:X})')
                result, finished = await asyncio.wait_for(f, 5)
                if result != 1:
                    raise RuntimeError(f'Board rejected rectangle {tx}')
                return (finished-started)*1000, len(values), sum(map(len, values)), op
            finally:
                pending.pop(tx, None)
                f.cancel()

        with winrt_parameters(client, args.throughput):
            await client.start_notify(status, on_ack)
            mtu = min(247, ch.max_write_without_response_size+3)
            if mtu != 247:
                raise RuntimeError(f'This benchmark requires 244-byte GATT values; got {mtu-3}')
            base = backdrop().big_endian()
            started = time.perf_counter()
            for y in range(0, 240, 6):
                _, parts, octets, op = await push(raw_region(base, 0, y, 320, 6), True)
                counts[op] += 1
                counts['frags'] += parts
                counts['bytes'] += octets
            print(f'BASE {time.perf_counter()-started:.3f}s: {dict(counts)}', flush=True)
            totals = {m: [] for m in ('mixed', 'raw')}
            by_widget = {m: [[] for _ in MODES] for m in totals}
            by_offset = {m: [[] for _ in MODES] for m in totals}
            traffic = {m: Counter() for m in totals}
            tick = time.perf_counter()
            misses = 0
            for i in range(args.samples):
                await asyncio.sleep(max(0, tick-time.perf_counter()))
                tick += args.period
                start = time.perf_counter()
                rendered = tuple(regions(dashboard_values(i)))
                render_ms = (time.perf_counter()-start)*1000
                order = ('mixed', 'raw') if i % 2 == 0 else ('raw', 'mixed')
                if not args.compare:
                    order = ('mixed',)
                out = []
                for mode in order:
                    start = time.perf_counter()
                    for w, (mixed, raw, compress) in enumerate(rendered):
                        if mode == 'mixed':
                            ms, fragments, octets, op = await push(mixed, compress, MODES[w])
                        else:
                            ms, fragments, octets, op = await push(raw, False, 0xA2)
                        by_widget[mode][w].append(ms)
                        by_offset[mode][w].append((time.perf_counter()-start)*1000)
                        traffic[mode]['fragments'] += fragments
                        traffic[mode]['bytes'] += octets
                    elapsed = (time.perf_counter()-start)*1000
                    # Include a single copy of shared render cost for each hypothetical route.
                    totals[mode].append(elapsed+render_ms)
                    out.append(f'{mode}={elapsed+render_ms:.1f}ms')
                if time.perf_counter() > tick:
                    misses += 1
                    tick = time.perf_counter() + args.period
                print(f'{i+1:03} {dashboard_values(i)} '+ ' '.join(out), flush=True)
            for mode, times in totals.items():
                if not times:
                    continue
                print(f'{mode.upper()} round {stats(times)} {dict(traffic[mode])}')
                for i, values in enumerate(by_widget[mode]):
                    print(f'  {LABELS[i]} A{(MODES[i] if mode == "mixed" else 0xA2)&15:X}: '
                          f'{stats(values)}; ACK offset {stats(by_offset[mode][i])}')
            print(f'Deadline misses (actual schedule, period {args.period:g} s): {misses}', flush=True)
            await asyncio.sleep(args.hold)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--address', required=True)
    p.add_argument('--id', required=True, type=panel_id)
    p.add_argument('--samples', type=int, default=30)
    p.add_argument('--period', type=float, default=1)
    p.add_argument('--hold', type=float, default=0)
    p.add_argument('--compare', action='store_true', help='also send identical pixels as A2; alternate order')
    p.add_argument('--throughput', action='store_true')
    a = p.parse_args()
    if not 1 <= a.samples <= 3600 or not math.isfinite(a.period) or a.period <= 0 or not math.isfinite(a.hold) or a.hold < 0:
        p.error('invalid sample count, period or hold')
    asyncio.run(run(a))


if __name__ == '__main__':
    main()
