#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
"""mkflash.py: join a kernel and a root filesystem into the V2802RH's flash image.

Usage: mkflash.py KERNEL ROOTFS OUTPUT

The image covers the flash from 0x27000, where the boot loader starts the
kernel, to 0x3e0000, where the unit's own data begins, which it must never
reach: the partitions k0, r0 and config of vsol-v2802rh.dts, each filled up
with erased flash (0xff), config being empty.
"""

import struct
import sys
import zlib

KERNEL = 0x1B0000
ROOTFS = 0x1E9000
CONFIG = 0x020000


def join(kernel, rootfs):
    """The image, or ValueError with what is wrong."""
    if len(kernel) < 64 or kernel[:4] != b"\x27\x05\x19\x56":
        raise ValueError("the kernel is not a uImage")
    size, crc = struct.unpack(">I", kernel[12:16])[0], struct.unpack(">I", kernel[24:28])[0]
    if len(kernel) != 64 + size or zlib.crc32(kernel[64:]) != crc:
        raise ValueError("the kernel is not whole")
    if rootfs[:4] != b"hsqs":
        raise ValueError("the root filesystem is not SquashFS")
    for name, data, room in (("kernel", kernel, KERNEL), ("root filesystem", rootfs, ROOTFS)):
        if len(data) > room:
            raise ValueError("the %s is %d bytes, its partition %d" % (name, len(data), room))
    return kernel.ljust(KERNEL, b"\xff") + rootfs.ljust(ROOTFS, b"\xff") + b"\xff" * CONFIG


def main(argv):
    if len(argv) != 3:
        sys.exit("usage: mkflash.py KERNEL ROOTFS OUTPUT")
    with open(argv[0], "rb") as handle:
        kernel = handle.read()
    with open(argv[1], "rb") as handle:
        rootfs = handle.read()
    try:
        image = join(kernel, rootfs)
    except ValueError as err:
        sys.exit("mkflash: %s" % err)
    with open(argv[2], "wb") as handle:
        handle.write(image)
    print("mkflash: %#x bytes, CRC32 %08x" % (len(image), zlib.crc32(image)))


if __name__ == "__main__":
    main(sys.argv[1:])
