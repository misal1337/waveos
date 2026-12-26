#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# Post-image wrapper for the VSOL V2802RH: mkflash.py makes the kernel's
# image, the shared script the root filesystem, and mkflash.py of both
# flash.bin, which the boot loader or a programmer writes at 0x27000, and
# waveos-vsol.img, which the update page of the maker's firmware takes, and
# ours.
set -eu
export BOARD_COMPAT="vsol,v2802rh"
export SKIP_WEB_INSTALL=1
here=$(cd "$(dirname "$0")" && pwd)
make_image() {
	"${PYTHON:-python3}" "$here/mkflash.py" "$@"
}
make_image kernel "$1/vmlinuz.bin" "$SOURCE_DATE_EPOCH" "$1/uImage"
"$here/../dfp-34x-2c3/post-image.sh" "$@"
cd "$1"
rm -f update.bin web-install.tar SHA256SUMS
version=$(sed -n 's/^VERSION_ID=//p' "$TARGET_DIR/etc/os-release" | tr -d '"')
make_image flash k0.uImage r0.squashfs flash.bin
make_image web k0.uImage r0.squashfs "$version" waveos-vsol.img
sha256sum k0.uImage r0.squashfs flash.bin waveos-vsol.img >SHA256SUMS
