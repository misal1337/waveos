#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# The first sign-in on the root filesystem of a finished image: ubusd, onu-act
# and the status daemon as they are in it, on an emulated processor. It signs
# in without a password, sets one, and signs in with it.
#
# Usage: first-start-image.sh ROOTFS.squashfs   (as root, with qemu-user-static)
set -eu
image=$1
top=$(mktemp -d)
root=$top/root
pids=
finish() {
	for p in $pids; do kill "$p" 2>/dev/null || true; done
	sleep 1
	umount "$root/config" "$root/run" "$root/proc" "$root/dev" 2>/dev/null || true
	rm -rf --one-file-system "$top"
}
trap finish EXIT
unsquashfs -q -n -no-xattrs -d "$root" "$image" >/dev/null
mount -t proc proc "$root/proc"
mount --bind /dev "$root/dev"
mount -t tmpfs tmpfs "$root/run"
mount -t tmpfs tmpfs "$root/config"
on() { chroot "$root" /bin/sh -c "export PATH=/usr/sbin:/usr/bin:/sbin:/bin; $1"; }
fail() {
	echo "FAIL: $1"
	cat "$top"/*.log "$root/run/pond/log" 2>/dev/null || true
	exit 1
}

on 'mkdir -p /run/ubus /run/omcid /run/dhcp6d /run/pond; umask 077; onu-config load' >"$top/load.log" 2>&1 ||
	echo "onu-config load: not all of it, without the board"
on 'exec ubusd' >"$top/ubusd.log" 2>&1 &
pids="$pids $!"
sleep 2
on 'exec /usr/lib/onu/onu-act' >"$top/act.log" 2>&1 &
pids="$pids $!"
sleep 2
on 'ubus list' >"$top/list" 2>"$top/list.log" || true
grep -qx onu-act "$top/list" || fail "onu-act is not on the bus"
echo "onu-act is on the bus, with $(on 'ubus -v list onu-act' | grep -c '":{') methods"

on 'chown pond:pond /run/pond; exec pond -u pond -l http://127.0.0.1:8099 -t /run/pond/token -m /run/pond/monitor-token' \
	>"$top/pond.log" 2>&1 &
pids="$pids $!"
at=http://127.0.0.1:8099/api
for _ in 1 2 3 4 5 6 7 8 9 10; do
	curl -s "$at/health" | grep -q '"ok":true' && break
	sleep 1
done
sleep 3
health=$(curl -s "$at/health")
echo "health: $health"
echo "$health" | grep -q '"setup":true' || fail "the panel does not ask for a password"

# WHAT STATUS PATH BODY [curl's arguments]
ask() {
	what=$1 want=$2 path=$3 body=$4
	shift 4
	got=$(curl -s -m 60 -o "$top/answer" -w '%{http_code}' -H 'X-Pond: 1' \
		-H 'Content-Type: application/json' "$@" -d "$body" "$at/$path")
	echo "$what: $got $(head -c 200 "$top/answer")"
	[ "$got" = "$want" ] || fail "$what: $got, not $want"
}
ask "sign-in without a password" 200 auth/login '{"user":"admin","secret":""}' -c "$top/jar"
ask "setting one" 200 auth/password '{"current":"","next":"Test-pass-1"}' -b "$top/jar"
curl -s "$at/health" | grep -q '"setup":false' || fail "the panel still asks for a password"
ask "a wrong one" 401 auth/login '{"user":"admin","secret":"Test-pass-2"}'
ask "sign-in with it" 200 auth/login '{"user":"admin","secret":"Test-pass-1"}' -c "$top/jar"
on 'cut -d: -f1,2 /run/shadow' | grep -q '^admin:\$' || fail "ssh and telnet have no password"
echo "the first sign-in works"
