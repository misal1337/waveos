#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# Post-image wrapper for the VSOL V2802RH: mkflash.py makes the kernel's
# image, the shared script the root filesystem, and mkflash.py of both
# flash.bin, which the boot loader or a programmer writes at 0x27000, and
# waveos-vsol.img, which our own update page takes. waveos-vsol-installer.img
# is the kernel with onu-installer alone, small enough for the update page of
# the maker's firmware: it takes waveos-vsol.img in its turn.
set -eu
export BOARD_COMPAT="vsol,v2802rh"
export SKIP_WEB_INSTALL=1
here=$(cd "$(dirname "$0")" && pwd)
make_image() {
	"${PYTHON:-python3}" "$here/mkflash.py" "$@"
}
trees=$(mktemp -d "${TMPDIR:-/tmp}/vsol-image.XXXXXX")
trap 'rm -rf "$trees"' EXIT

# WaveOS itself does without the installer; the target tree stays as it is.
mkdir -p "$trees/system" "$trees/installer"
cp -RPp "$TARGET_DIR/." "$trees/system/"
rm "$trees/system/usr/lib/onu/onu-installer"

make_image kernel "$1/vmlinuz.bin" "$SOURCE_DATE_EPOCH" "$1/uImage"
TARGET_DIR=$trees/system "$here/../dfp-34x-2c3/post-image.sh" "$@"

# The installer's root filesystem: the program as init, and its libraries.
tree=$trees/installer
mkdir -p "$tree/sbin" "$tree/lib" "$tree/usr/lib" "$tree/dev" "$tree/proc" "$tree/sys"
cp -p "$TARGET_DIR/usr/lib/onu/onu-installer" "$tree/sbin/init"
cp -Pp "$TARGET_DIR"/lib/ld-uClibc* "$TARGET_DIR"/lib/libuClibc-* "$TARGET_DIR"/lib/libc.so* "$tree/lib/"
cp -Pp "$TARGET_DIR"/usr/lib/libz.so* "$tree/usr/lib/"
(
	epoch=$SOURCE_DATE_EPOCH
	unset SOURCE_DATE_EPOCH
	"$HOST_DIR/bin/mksquashfs" "$tree" "$1/installer.squashfs" \
		-noappend -quiet -no-progress -reproducible \
		-comp xz -b 64K -nopad -no-xattrs -no-exports \
		-all-root -root-mode 755 -all-time "$epoch" -mkfs-time "$epoch"
)

cd "$1"
rm -f update.bin web-install.tar SHA256SUMS
version=$(sed -n 's/^VERSION_ID=//p' "$TARGET_DIR/etc/os-release" | tr -d '"')
make_image flash k0.uImage r0.squashfs flash.bin
make_image web k0.uImage r0.squashfs "$version" waveos-vsol.img
make_image installer k0.uImage installer.squashfs installer waveos-vsol-installer.img
sha256sum k0.uImage r0.squashfs flash.bin waveos-vsol.img waveos-vsol-installer.img >SHA256SUMS
