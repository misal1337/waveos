#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# Post-image wrapper for the VSOL V2802RH: the shared script makes the kernel
# and the root filesystem, and mkflash.py joins them into flash.bin, which the
# boot loader writes at 0x27000. The board has one system and no way to write
# another from the running one, so the update files are left out.
set -eu
export BOARD_COMPAT="vsol,v2802rh"
export MKWEB_KERNEL_PART=0x1b0000
export MKWEB_ROOTFS_PART=0x1e9000
export MKWEB_SHIPPED_KERNEL=0x1b0000
export MKWEB_SHIPPED_ROOTFS=0x1e9000
here=$(cd "$(dirname "$0")" && pwd)
"$here/../dfp-34x-2c3/post-image.sh" "$@"
cd "$1"
rm -f update.bin web-install.tar SHA256SUMS
"${PYTHON:-python3}" "$here/mkflash.py" k0.uImage r0.squashfs flash.bin
sha256sum k0.uImage r0.squashfs flash.bin >SHA256SUMS
