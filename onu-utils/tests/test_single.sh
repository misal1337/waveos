#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# Tests of the update of a board that holds one system (src/single.c), on a
# flash made of files: the files are packed by the image build's mkflash.py.

set -u
HERE=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${BUILD:-$HERE/build}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT

python3 - "$HERE/../br2-external/board/vsol_v2802rh" "$T" <<'P'
import struct, sys
sys.path.insert(0, sys.argv[1])
import mkflash
t = sys.argv[2]
def fs(seed, n):
    b = bytearray((i * 13 + seed) & 0xff for i in range(n))
    b[:4] = b"hsqs"; b[40:48] = struct.pack("<Q", n)
    return bytes(b)
kernel = mkflash.kernel_image(bytes((i * 7) & 0xff for i in range(300000)), 0)
good = mkflash.web_file(kernel, fs(1, 400000), "v1.0-test")
open(t + "/good", "wb").write(good)
bad = bytearray(good); bad[0x5000] ^= 1
open(t + "/bad", "wb").write(bad)
# Two damaged words that leave the 16-bit sum as it was.
swap = bytearray(good); o = 64 + 0x1b0000 + 1000
swap[o:o + 2], swap[o + 2:o + 4] = swap[o + 2:o + 4], swap[o:o + 2]
open(t + "/swapped", "wb").write(swap)
open(t + "/short", "wb").write(good[:-100])
body = bytearray(b"\x11" * 200000)
body[0:13] = b"J[,mV1.2.2-1\0"; body[0x40:0x52] = b"J[,mweblogounknow\0"
stock = mkflash.header(bytes(body), 5) + bytes(body)
open(t + "/stock", "wb").write(stock)
other = bytearray(stock); other[0x84:0x88] = b"xxxx"
open(t + "/other", "wb").write(other)
P
[ $? -eq 0 ] || { echo "FAIL: the files were not made"; exit 1; }

mkdir -p "$T/proc" "$T/dev"
cat >"$T/proc/mtd" <<'M'
dev:    size   erasesize  name
mtd0: 001b0000 00001000 "k0"
mtd1: 001e9000 00001000 "r0"
mtd2: 00020000 00001000 "config"
mtd3: 00020000 00001000 "osk"
M
fresh() {
	python3 -c '
import sys
for n, size in ((0, 0x1b0000), (1, 0x1e9000), (2, 0x20000), (3, 0x20000)):
    open("%s/dev/mtd%d" % (sys.argv[1], n), "wb").write(bytes([0x50 + n]) * size)' "$T"
}
failures=0
checks=0
check() {
	checks=$((checks + 1))
	if ! eval "$1"; then
		failures=$((failures + 1))
		echo "  FAIL: $1"
	fi
}
flash() { cat "$T/dev/mtd0" "$T/dev/mtd1"; }
write() {
	out=$(ONU_ROOT=$T "$BUILD/onu-update" "$@" 2>"$T/err")
	rc=$?
}
before() { fresh; flash | cksum; }

# Ours: the payload from the kernel on, and nothing else.
fresh
write check "$T/good"
check '[ $rc -eq 0 ]'
check '[ "$(flash | cksum)" = "$(fresh; flash | cksum)" ]'
write write - <"$T/good"
check '[ $rc -eq 0 ]'
check 'echo "$out" | grep -qx VERSION=v1.0-test'
check 'echo "$out" | grep -qx SHIPPED=0'
n=$(($(wc -c <"$T/good") - 64))
check '[ "$(flash | head -c $n | cksum)" = "$(tail -c +65 "$T/good" | cksum)" ]'
check '[ "$(tr -d "R" <"$T/dev/mtd2" | wc -c)" -eq 0 ]'
check '[ "$(tr -d "S" <"$T/dev/mtd3" | wc -c)" -eq 0 ]'

# The maker's: with its header.
write write "$T/stock"
check '[ $rc -eq 0 ]'
check 'echo "$out" | grep -qx VERSION=V1.2.2-1'
check 'echo "$out" | grep -qx SHIPPED=1'
check '[ "$(flash | head -c $(wc -c <"$T/stock") | cksum)" = "$(cksum <"$T/stock")" ]'

# A file that is not whole, or not for this board, writes nothing.
want=$(before)
for f in bad swapped short other; do
	write write "$T/$f"
	check '[ $rc -ne 0 ] && [ -s "$T/err" ]'
	check '[ "$(flash | cksum)" = "$want" ]'
done

# The settings' partition: another firmware's data goes, JFFS2 and an empty
# one stay.
python3 -c 'open("'"$T"'/empty", "wb").write(b"\xff" * 0x20000)'
fresh
write clear-config
check '[ $rc -eq 0 ] && cmp -s "$T/dev/mtd2" "$T/empty"'
write clear-config
check '[ $rc -eq 0 ] && cmp -s "$T/dev/mtd2" "$T/empty"'
python3 -c '
b = bytearray(b"\xff" * 0x20000); b[0x3000:0x3004] = b"\x19\x85\x20\x03"; b[0x100] = 1
open("'"$T"'/dev/mtd2", "wb").write(b)'
want=$(cksum <"$T/dev/mtd2")
write clear-config
check '[ $rc -eq 0 ] && [ "$(cksum <"$T/dev/mtd2")" = "$want" ]'

echo "test_single: $checks checks, $failures failed"
[ $failures -eq 0 ]
