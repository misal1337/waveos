#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
"""mkflash.py: the V2802RH's images.

Usage: mkflash.py kernel VMLINUZ EPOCH UIMAGE
       mkflash.py flash KERNEL ROOTFS OUTPUT
       mkflash.py web KERNEL ROOTFS VERSION OUTPUT
       mkflash.py installer KERNEL ROOTFS VERSION OUTPUT

"kernel" makes a U-Boot image of a kernel that unpacks itself. The boot
loader copies it as it is, since the maker's update page looks for a mark at a
fixed place of the file, which is inside the kernel: a compressed one could
not have it there.

"flash" covers the flash from 0x27000, where the boot loader starts the
kernel, to 0x3e0000, where the unit's own data begins, which it must never
reach: the partitions k0, r0 and config of vsol-v2802rh.dts, each filled up
with erased flash (0xff), config being empty.

"web" is the file for the maker's update page and for our own
(onu-utils/src/single.c): the kernel and the root filesystem behind a header
of 64 bytes, which the page checks and, with bit 0 of its type clear, does not
write; and a trailer that our own page checks. The maker's page has too little
memory for WaveOS, though, so "installer" is the same with a small root
filesystem (onu-utils/src/onu-installer.c), no larger than a file that the
page is known to take.
"""

import hashlib
import struct
import sys
import zlib

KERNEL = 0x1B0000
ROOTFS = 0x1E9000
CONFIG = 0x020000
LOAD = 0x80900000
ENTRY = LOAD + 0x80
MARK = b"J[,mweblogounknow\0"
# The most the update page of the maker's V1.2.2 takes in one request; the
# form around the file has some hundred bytes of it.
PAGE = 0x382FFF - 0x400
# The page keeps a part of the file in spare flash and the rest in memory, and
# a larger file leaves less of the first: the maker's V1.2.2 needs about 1 MB
# of memory, WaveOS 3.3 MB, which there is not. This is the size of V1.2.2.
TAKEN = 2331624


def kernel_image(vmlinuz, epoch):
    """The U-Boot image of a kernel linked at ENTRY that unpacks itself."""
    data = MARK.ljust(ENTRY - LOAD, b"\0") + vmlinuz
    head = struct.pack(">7I4B32s", 0x27051956, 0, epoch, len(data), LOAD, ENTRY,
                       zlib.crc32(data), 5, 5, 2, 0, b"WaveOS")
    return head[:4] + struct.pack(">I", zlib.crc32(head)) + head[8:] + data


def header(payload, kind):
    """The 64 bytes in front of @payload, which make its 16-bit sum 0xffff."""
    padded = payload + b"\0" * (len(payload) & 1)
    total = sum(struct.unpack(">%dH" % (len(padded) // 2), padded))
    while total >> 16:
        total = (total & 0xFFFF) + (total >> 16)
    head = bytearray(64)
    struct.pack_into(">4IHB", head, 0, 0xA0000003, 0x80000000, len(payload), 0x80000000,
                     0xFFFF - total, kind)
    head[0x13:0x1A] = b"WaveOS\0"
    head[0x2C:0x34] = b"router.\0"
    struct.pack_into(">I", head, 0x34, 0x10)
    struct.pack_into(">I", head, 0x3C, 0xBFC27000)
    return bytes(head)


def web_file(kernel, rootfs, version, page=PAGE):
    """The file for an update page, or ValueError with what is wrong."""
    join(kernel, rootfs)
    name = version.encode("ascii")
    if not 0 < len(name) < 32 or kernel[64:64 + len(MARK)] != MARK:
        raise ValueError("no version, or the kernel is not of mkflash.py kernel")
    body = kernel.ljust(KERNEL, b"\xff") + rootfs + b"WaveOSv1" + name.ljust(32, b"\0")
    body += hashlib.sha256(body).digest()
    if 64 + len(body) > min(page, 64 + KERNEL + ROOTFS):
        raise ValueError("the file is %d bytes, the page takes %d" % (64 + len(body), page))
    return header(body, 4) + body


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


def read(name):
    with open(name, "rb") as handle:
        return handle.read()


def main(argv):
    try:
        if len(argv) == 4 and argv[0] == "kernel":
            image = kernel_image(read(argv[1]), int(argv[2]))
        elif len(argv) == 4 and argv[0] == "flash":
            image = join(read(argv[1]), read(argv[2]))
        elif len(argv) == 5 and argv[0] == "web":
            image = web_file(read(argv[1]), read(argv[2]), argv[3])
        elif len(argv) == 5 and argv[0] == "installer":
            image = web_file(read(argv[1]), read(argv[2]), argv[3], TAKEN)
        else:
            sys.exit("usage: mkflash.py kernel|flash|web|installer ... (see the file)")
    except ValueError as err:
        sys.exit("mkflash: %s" % err)
    with open(argv[-1], "wb") as handle:
        handle.write(image)
    print("mkflash: %s is %d bytes" % (argv[-1], len(image)))


if __name__ == "__main__":
    main(sys.argv[1:])
