# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""J-Link SWD + DA14585 SRAM helper; back up, program sectors, verify byte for byte."""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
BLOCK = 0x4000
LIMIT = 0x74000
SIZE = 0x80000


def update_banks(original, firmware):
    """Overlay only headers and applications; reject a different boot layout."""
    banks = (0x2000, 0x14000)
    product = 0x38000
    if (len(original) != SIZE or len(firmware) != product + 24 or
            firmware[:2] != b'\x70\x50' or firmware[product:product+2] != b'\x70\x52' or
            struct.unpack_from('<II', firmware, product+4) != banks or
            original[:banks[0]] != firmware[:banks[0]] or
            original[product:product+24] != firmware[product:]):
        raise ValueError('Unexpected installed boot layout; no writes issued')
    wanted = bytearray(original)
    for at, end, bank_id in zip(banks, (banks[1], 0x2E000), (1, 0)):
        if firmware[at:at+4] != bytes((0x70, 0x51, 0xAA, bank_id)):
            raise ValueError('Unexpected new bank header; no writes issued')
        length, crc = struct.unpack_from('<II', firmware, at+4)
        stop = at + 64 + length
        if not 192 <= length or stop > end or zlib.crc32(firmware[at+64:stop]) != crc:
            raise ValueError('Invalid new bank image; no writes issued')
        wanted[at:stop] = firmware[at:stop]
    # Update the lower-priority bank first, committing each bank's header last.
    order = [off for at, end in ((banks[1], 0x2E000), (banks[0], banks[1]))
             for off in range(end-0x1000, at-1, -0x1000)]
    return bytes(wanted), order


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('gcc', type=Path)
    source_image = p.add_mutually_exclusive_group()
    source_image.add_argument('--image', type=Path, help='full 0x74000-byte image')
    source_image.add_argument('--firmware', type=Path, help='firmware partition; update only the two application banks on an initialized board')
    p.add_argument('--allow-blank', action='store_true', help='allow provision of a chip independently read as entirely erased')
    p.add_argument('--backup', type=Path, required=True)
    p.add_argument('--jlink', default=r'C:\Program Files (x86)\SEGGER\JLink_V632i\JLink.exe')
    args = p.parse_args()
    if args.backup.exists():
        p.error('Backup destination already exists')
    helper = ROOT / 'fwB/build-swd-flash-win/esl.bin'
    nm = subprocess.check_output([args.gcc/'arm-none-eabi-nm.exe', helper.with_suffix('.elf')], text=True)
    data, mailbox = [int(re.search(rf'^([0-9a-f]+) [bB] {sym}$', nm, re.M)[1], 16)
                     for sym in ('swd_data', 'swd_mailbox')]
    def run(commands):
        result = subprocess.run([args.jlink, '-Device', 'Cortex-M0', '-If', 'SWD', '-Speed', '1000',
                                 '-AutoConnect', '0', '-ExitOnError', '1'], input='\n'.join(['connect', *commands, 'exit'])+'\n',
                                text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=25)
        if result.returncode or 'Cortex-M0 identified' not in result.stdout or re.search(r'(?im)^.*(?:failed|error:).*$', result.stdout):
            raise RuntimeError(result.stdout)
        return result.stdout
    def word(log, addr):
        found = re.findall(rf'{addr:08x}\s*=\s*([0-9a-f]+)', log, re.I)
        if not found:
            raise RuntimeError(log)
        return int(found[-1], 16)
    image = args.image.read_bytes() if args.image else None
    if image is not None and (len(image) != LIMIT or image[:2] != b'\x70\x50' or image[0x38000:0x38002] != b'\x70\x52' or image[0x40000:0x40004] != b'R565' or image[0x6a000:0x6a004] != b'ESR1'):
        p.error('Unexpected combined image layout')
    with tempfile.TemporaryDirectory(prefix='eslswd-') as name:
        tmp = Path(name)
        source = tmp/'helper.bin'
        source.write_bytes(helper.read_bytes())
        ctrl = word(run(['mem16 0x50000012 1']), 0x50000012)
        ctrl = (ctrl & 0x7ffc) | 0x8002
        run(['h', f'loadbin "{source}", 0x07FC0000', f'w2 0x50000012 0x{ctrl:X}', 'sleep 1800'])
        identity = word(run(['h', f'mem32 0x{mailbox+16:X} 1', 'g']), mailbox+16)
        if identity != 0xa14013:
            raise RuntimeError(f'Unsupported attached Flash JEDEC: 0x{identity:06X}; no writes issued')
        print(f'JEDEC {identity:06X}', flush=True)
        staging = tmp/'staging.bin'
        def transfer(offset, length, payload=None, append=()):
            mode = 1 if payload is None else 2
            commands = ['h']
            if payload is not None:
                staging.write_bytes(payload)
                commands += [f'loadbin "{staging}", 0x{data:X}']
            commands += [f'w4 0x{mailbox+4:X} 0x{offset:X}', f'w4 0x{mailbox+8:X} 0x{length:X}',
                         f'w4 0x{mailbox+12:X} 0', f'w4 0x{mailbox:X} {mode}', 'g',
                         'sleep 2000' if mode == 2 else 'sleep 550', 'h', f'mem32 0x{mailbox+12:X} 1', *append, 'g']
            log = run(commands)
            if word(log, mailbox+12) != 0x600d0000 | mode:
                raise RuntimeError(f'Flash operation not complete at 0x{offset:X}:\n{log}')
        def read(offset, length):
            dest = tmp/f'read-{offset:05x}.bin'
            transfer(offset, length, append=(f'savebin "{dest}", 0x{data:X}, 0x{length:X}',))
            blob = dest.read_bytes()
            if len(blob) != length:
                raise RuntimeError(f'Short SWD read at {offset:X}')
            return blob
        original = b''.join(read(at, BLOCK) for at in range(0, SIZE, BLOCK))
        args.backup.write_bytes(original)
        print(f'Backup {len(original)} bytes, SHA256 {hashlib.sha256(original).hexdigest()}', flush=True)
        for at in (0, 0x2000, 0x14000, 0x38000, 0x40000, 0x6a000, 0x74000):
            print(f'Flash at {at:05X}={original[at:at+16].hex()}', flush=True)
        if args.firmware:
            expected, sectors = update_banks(original, args.firmware.read_bytes())
            for at in sectors:
                wanted = expected[at:at+0x1000]
                if wanted == original[at:at+0x1000]:
                    continue
                transfer(at, len(wanted), wanted)
                if read(at, len(wanted)) != wanted:
                    raise RuntimeError(f'Immediate readback mismatch at 0x{at:X}; stop')
                print(f'Verified application sector 0x{at:05X}', flush=True)
            actual = b''.join(read(at, BLOCK) for at in range(0, SIZE, BLOCK))
            if actual != expected:
                raise RuntimeError('Final byte comparison failed')
            print('Final comparison: both application banks updated; all other bytes unchanged', flush=True)
            run(['h', f'w2 0x50000012 0x{ctrl & ~3:X}', 'sleep 1000'])
            return
        if image is None:
            return
        blank = original == b'\xff' * SIZE
        if not (blank and args.allow_blank) and (original[:2] != b'\x70\x50' or original[0x38000:0x38002] != b'\x70\x52' or original[:0x40000] == original[0x40000:]):
            raise RuntimeError('Unexpected original boot layout or high-address alias; no writes issued')
        order = (0x40000, *(at for at in range(BLOCK, LIMIT, BLOCK) if at != 0x40000), 0)
        for at in order:
            wanted = image[at:at+BLOCK]
            if wanted == original[at:at+BLOCK]:
                continue
            transfer(at, len(wanted), wanted)
            if read(at, len(wanted)) != wanted:
                raise RuntimeError(f'Immediate readback mismatch at 0x{at:X}; stop')
            if at == 0x40000 and read(0, BLOCK) != original[:BLOCK]:
                raise RuntimeError('High-address write changed the low address block; stop')
            print(f'Verified 0x{at:05X}-0x{at+len(wanted)-1:05X}', flush=True)
        actual = b''.join(read(at, BLOCK) for at in range(0, SIZE, BLOCK))
        if actual != image + original[LIMIT:]:
            raise RuntimeError('Final byte comparison failed')
        print('Final comparison: merged image and preserved tail exact', flush=True)
        run(['h', 'mem16 0x50000012 1', f'w2 0x50000012 0x{ctrl & ~3:X}', 'sleep 1000'])


if __name__ == '__main__':
    main()
