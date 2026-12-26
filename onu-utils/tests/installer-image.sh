#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# test_installer.sh with the installer of a finished image, on an emulated
# processor, and the finished WaveOS file.
#
# Usage: installer-image.sh IMAGES_DIR
set -eu
here=$(cd "$(dirname "$0")" && pwd)
images=$(cd "$1" && pwd)
tree=$(mktemp -d)
trap 'rm -rf "$tree"' EXIT
unsquashfs -q -n -no-xattrs -d "$tree/root" "$images/installer.squashfs" >/dev/null
ls -lR "$tree/root"
for d in dev proc sys; do [ -d "$tree/root/$d" ]; done
INSTALLER="qemu-mips -L $tree/root $tree/root/sbin/init" GOOD=$images/waveos-vsol.img \
	sh "$here/test_installer.sh"
