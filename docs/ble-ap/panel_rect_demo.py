# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Run the 64x32 two-color rectangle demo on an ESL_RECT_DEMO RAM build."""
import argparse
import asyncio
import statistics
import struct
import time
import zlib

from panel_client import SERVICE_UUID, STATUS_UUID, TILE_UUID
from panel_stream import TileStream
from test_panel_lights_demo import FONT

RECT_UUID = '8d31a865-ea91-456f-92a3-97e2db490006'
X, Y, W, H = 128, 96, 64, 32
NX, NY = 240-Y-H, X
BG, FG = 0x1084, 0x07ff


def mask(value):
    text = f'{value:02d}'
    pixels = bytearray(W*H//8)
    for row in range(W):
        for col in range(H):
            x, y = row, H-1-col
            if 10 <= x < 54 and 2 <= y < 30:
                char, dx = divmod(x-10, 24)
                if dx < 20 and FONT[text[char]][(y-2)//4] & (16 >> (dx//4)):
                    pos = row*H+col
                    pixels[pos//8] |= 128 >> (pos%8)
    return bytes(pixels)


def fragments(tx, data, limit, corrupt=False):
    head = struct.pack('<B7HI', 0xa0, tx, NX, NY, H, W, BG, FG, zlib.crc32(data) ^ corrupt)
    at = limit-len(head)
    yield head + data[:at]
    while at < len(data):
        yield struct.pack('<BHH', 0xa1, tx, at) + data[at:at+limit-5]
        at += limit-5


def tiles(data):
    for row in range(0,W,16):
        for col in range(0,H,16):
            idx = ((NY+row)//16)*15+(NX+col)//16
            positions = ((row+y)*H+col+x for y in range(16) for x in range(16))
            pixels = b''.join(struct.pack('>H', FG if data[p//8] & (128 >> (p%8)) else BG) for p in positions)
            yield idx, '', pixels


async def demo(args):
    from bleak import BleakClient, BleakScanner
    device = await BleakScanner.find_device_by_filter(lambda d,a: d.address.casefold()==args.address.casefold(),
                                                       service_uuids=[SERVICE_UUID],timeout=18)
    if device is None:
        raise SystemExit('Target not found')
    async with BleakClient(device, timeout=12, winrt={'use_cached_services': False}) as c:
        svc = c.services.get_service(SERVICE_UUID)
        status = svc.get_characteristic(STATUS_UUID)
        rect = svc.get_characteristic(RECT_UUID)
        tile = svc.get_characteristic(TILE_UUID)
        if rect is None:
            raise SystemExit('Rectangle firmware not found')
        async def read():
            return bytes(await asyncio.wait_for(c.read_gatt_char(status,use_cached=False),5))
        info = await read()
        board = bytes.fromhex(args.id.replace(':',''))
        if len(info)!=12 or info[0]!=1 or info[2:8]!=board:
            raise SystemExit('Board identity mismatch')
        stream = TileStream(board)
        pending = {}
        def notify(sender,value):
            stream.on_ack(sender,value)
            if len(value)==12 and value[0]==1 and value[2:8]==board:
                tx,index=struct.unpack_from('<HH',value,8)
                f=pending.get(tx)
                if index==0xffff and f is not None and not f.done():
                    f.set_result(value[1])
        await asyncio.wait_for(c.start_notify(status,notify),5)
        async def send(ch,data):
            await asyncio.wait_for(c.write_gatt_char(ch,data,response=False),5)
        async def mono(tx, data, corrupt=False):
            f=asyncio.get_running_loop().create_future()
            pending[tx]=f
            packets=list(fragments(tx,data,min(244,rect.max_write_without_response_size),corrupt))
            started=time.monotonic()
            try:
                for packet in packets:
                    await send(rect,packet)
                code=await asyncio.wait_for(f,2)
                if code != (2 if corrupt else 1):
                    raise RuntimeError(f'Unexpected rectangle status {code}')
                return (time.monotonic()-started)*1000,len(packets)
            finally:
                pending.pop(tx,None)
        await mono(60000,mask(0),True)
        print('Corrupted CRC rejected',flush=True)
        results={'tile':[], 'rect':[]}
        for mode in results:
            for i in range(args.count):
                value=(i+1 if mode=='tile' else 90-i)%100
                data=mask(value)
                if mode=='tile':
                    started=time.monotonic()
                    stat=await stream.send(tiles(data),lambda p:send(tile,p),read,mtu=min(247,tile.max_write_without_response_size+3),
                                           window=8,notify=True,timeout=5,progress=lambda *_:None)
                    ms, count=(time.monotonic()-started)*1000, stat.fragments
                else:
                    ms,count=await mono(61000+i,data)
                results[mode].append(ms)
                print(f'{mode} {value:02}: {ms:.1f} ms, {count} fragments',flush=True)
                await asyncio.sleep(args.hold)
        for mode,values in results.items():
            p95=sorted(values)[(95*len(values)+99)//100-1]
            print(f'{mode}: n={len(values)}, median={statistics.median(values):.1f} ms, p95={p95:.1f} ms',flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--address',required=True)
    p.add_argument('--id',required=True)
    p.add_argument('--count',type=int,choices=range(1,101),default=20)
    p.add_argument('--hold',type=float,default=0.65)
    asyncio.run(demo(p.parse_args()))
