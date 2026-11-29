#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""校验 fwB 的完整 SPI Flash 镜像与同目录的 esl.bin。"""
import argparse
import hashlib
import struct
import zlib
from pathlib import Path

BANK_OFFSETS = (0x2000, 0x14000)
PRODUCT_OFFSET = 0x38000
PRODUCT_SIZE = 24
IMAGE_HEADER_SIZE = 64
BOOTLOADER_SIZE = 6312
SYSRAM_BASE = 0x07FC0000
REF = Path(__file__).resolve().parent / "ref" / "community_419.bin"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def verify(data, app, reference):
    require(len(data) == PRODUCT_OFFSET + PRODUCT_SIZE, "镜像总长度错误")
    require(data[:2] == b"\x70\x50", "AN-B-001 签名错误")
    require(int.from_bytes(data[6:8], "big") == BOOTLOADER_SIZE, "引导程序长度错误")
    require(data[:BANK_OFFSETS[0]] == reference[:BANK_OFFSETS[0]], "引导区与参考镜像不一致")

    product = data[PRODUCT_OFFSET:]
    require(product[:2] == b"\x70\x52", "product header 签名错误")
    require(struct.unpack_from("<II", product, 4) == BANK_OFFSETS, "product header 的槽偏移错误")
    require(product == reference[PRODUCT_OFFSET:], "product header 与参考镜像不一致")

    for off, limit, image_id in zip(BANK_OFFSETS, (BANK_OFFSETS[1], PRODUCT_OFFSET), (1, 0)):
        header = data[off:off + IMAGE_HEADER_SIZE]
        require(header[:4] == bytes((0x70, 0x51, 0xAA, image_id)), f"槽 0x{off:X} 的头无效")
        size, crc = struct.unpack_from("<II", header, 4)
        start = off + IMAGE_HEADER_SIZE
        require(192 <= size <= limit - start, f"槽 0x{off:X} 的应用长度无效")
        payload = data[start:start + size]
        require(zlib.crc32(payload) == crc, f"槽 0x{off:X} 的 CRC32 错误")
        require(payload == app, f"槽 0x{off:X} 的应用与 esl.bin 不一致")

    sp, reset = struct.unpack_from("<II", app)
    require(sp % 8 == 0 and SYSRAM_BASE + len(app) < sp <= SYSRAM_BASE + 96 * 1024, "初始栈指针无效")
    require(reset & 1 and SYSRAM_BASE + 192 <= reset - 1 < SYSRAM_BASE + len(app), "复位向量无效")
    return sp, reset


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path, nargs="?", default=Path("build/full.img"))
    args = parser.parse_args()
    try:
        data = args.image.read_bytes()
        app = args.image.with_name("esl.bin").read_bytes()
        sp, reset = verify(data, app, REF.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"校验失败：{error}\n")

    print(f"镜像校验通过，大小 {len(data)} 字节，应用 {len(app)} 字节")
    print(f"SP=0x{sp:08X} Reset=0x{reset:08X} SHA256={hashlib.sha256(data).hexdigest()}")


if __name__ == "__main__":
    main()
