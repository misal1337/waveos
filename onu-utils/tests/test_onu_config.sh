#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 Paweł Phan <szop.hektar_1w@icloud.com>
#
# Tests of scripts/onu-config.sh, with onu-config of the build on a store in a
# file, empty at first, and stand-ins for ponid and for BusyBox's cryptpw.

set -u
HERE=$(cd "$(dirname "$0")/.." && pwd)
STORE_SCRIPT=$HERE/scripts/onu-config.sh
BUILD=${BUILD:-$HERE/build}
checks=0
failures=0

check() {
	checks=$((checks + 1))
	if ! eval "$1"; then
		failures=$((failures + 1))
		echo "  FAIL: $1"
	fi
}

setup() {
	T=$(mktemp -d)
	export ONU_ROOT=$T/root ONU_STORE=$T/store
	mkdir -p "$ONU_ROOT/run/dhcp6d" "$T/bin"
	: >"$ONU_STORE"
	printf '#!/bin/sh\nexit 0\n' >"$T/bin/logger"
	# chown is root's: the stand-in notes who is given what.
	printf '#!/bin/sh\necho "chown $*" >>"%s/chown.log"\n' "$T" >"$T/bin/chown"
	# ponid gives the shipped firmware's identity, until it is told to fail,
	# and a key that is named from the lines of ponid.asked.
	cat >"$T/bin/ponid" <<-EOF
	#!/bin/sh
	[ -e "$T/ponid.fail" ] && exit 1
	if [ "\$1" = -b ]; then
		printf "serial=ZZZZZZZZZZZZ\nmodel=TEST-1\n"
		exit
	fi
	if [ \$# -gt 0 ]; then
		sed -n "s/^\$1=//p" "$T/ponid.asked" 2>/dev/null | grep .
		exit
	fi
	printf "serial=XXXXXXXXXXXX\nploam_password=00112233445566778899\nmodel=TEST-1\n"
	EOF
	# cryptpw -m sha256 -S SALT: "$5$SALT$" and the password's bytes in hex,
	# which shows what it was given.
	cat >"$T/bin/cryptpw" <<-'EOF'
	#!/bin/sh
	[ "$1 $2 $3" = "-m sha256 -S" ] || exit 2
	IFS= read -r p
	printf '$5$%s$%s\n' "$4" "$(printf %s "$p" | od -An -tx1 | tr -d ' \n')"
	EOF
	# dropbearkey: -t ed25519 -f FILE writes a key with a NUL byte in it
	# and counts the keys made; -y -f FILE checks that FILE is such a key.
	cat >"$T/bin/dropbearkey" <<-EOF
	#!/bin/sh
	case "\$1" in
	-t)
		[ -e "\$4" ] && exit 1
		echo made >>"$T/keys.made"
		printf '\\000\\000\\000\\013ssh-ed25519\\000\\001%s\\377' "\$(date +%N)" >"\$4"
		;;
	-y)
		grep -q ssh-ed25519 "\$3" 2>/dev/null
		;;
	*) exit 2 ;;
	esac
	EOF
	# BusyBox's hexdump -v -e '/1 "%02x"' FILE, which the image has.
	cat >"$T/bin/hexdump" <<-'EOF'
	#!/bin/sh
	[ "$1 $2 $3" = '-v -e /1 "%02x"' ] || exit 2
	od -An -v -tx1 "$4" | tr -d ' \n'
	EOF
	chmod +x "$T/bin"/*
	PATH=$T/bin:$BUILD:$PATH
	mkdir -p "$ONU_ROOT/etc"
	printf 'root::19000:0:99999:7:::\ndaemon:*:::::::\n' >"$ONU_ROOT/etc/shadow.image"
}

teardown() {
	rm -rf "$T"
}

# The exit status of the last run is in rc, which check() would lose.
run() {
	"$STORE_SCRIPT" "$@" 2>/dev/null
	rc=$?
}

stored() {
	onu-config --store "$ONU_STORE" list | grep -q -x -F -e "$1"
}

settings() {
	printf '%s\n' MODE=passthrough WAN_VLAN=410 >"$ONU_ROOT/run/onu.conf"
	echo "user@example.net s3cret" >"$ONU_ROOT/run/onu-pppoe1"
}

echo "an empty store: the identity is the shipped firmware's"
setup
run load
check '[ $rc -eq 0 ]'
check 'grep -q -x serial=XXXXXXXXXXXX "$ONU_ROOT/run/onu-identity"'
check '[ ! -e "$ONU_ROOT/run/onu.conf" ]'
check '[ ! -e "$ONU_ROOT/run/onu-pppoe1" ]'
check '[ "$(cat "$ONU_ROOT/run/onu-store")" = defaults ]'
check '[ "$(cat "$ONU_ROOT/run/onu-identity-source")" = factory ]'
teardown

echo "a save takes the settings and the accounts into the store, never the identity"
setup
settings
run save
check '[ $rc -eq 0 ]'
check 'stored MODE=passthrough'
check 'stored WAN_VLAN=410'
check 'stored PPPOE1_USER=user@example.net'
check 'stored PPPOE1_SECRET=s3cret'
check '! stored PPPOE2_USER='
check '! stored PPPOE_USER='
check '! onu-config --store "$ONU_STORE" list | grep -q "^ID_"'
check '[ "$(cat "$ONU_ROOT/run/onu-store")" = saved ]'
check '[ "$(ls -l "$ONU_STORE" | cut -c1-10)" = -rw------- ]'
teardown

echo "load gives back what was saved, and the identity of the shipped firmware"
setup
settings
run save
rm -f "$ONU_ROOT/run/onu.conf" "$ONU_ROOT/run/onu-pppoe1"
run load
check '[ $rc -eq 0 ]'
check '[ "$(sort "$ONU_ROOT/run/onu-identity" | tr "\n" " ")" = "model=TEST-1 ploam_password=00112233445566778899 serial=XXXXXXXXXXXX " ]'
check '[ "$(cat "$ONU_ROOT/run/onu.conf" | tr "\n" " ")" = "MODE=passthrough WAN_VLAN=410 " ]'
check '[ "$(cat "$ONU_ROOT/run/onu-pppoe1")" = "user@example.net s3cret" ]'
check '[ "$(ls -l "$ONU_ROOT/run/onu-identity" | cut -c1-10)" = -rw------- ]'
check '[ "$(ls -l "$ONU_ROOT/run/onu-pppoe1" | cut -c1-10)" = -rw------- ]'
check '[ "$(ls -l "$ONU_ROOT/run/onu.conf" | cut -c1-10)" = -rw-r--r-- ]'
check '[ "$(cat "$ONU_ROOT/run/onu-store")" = loaded ]'
check '[ "$(cat "$ONU_ROOT/run/onu-identity-source")" = factory ]'
teardown

echo "the store's ID_ keys go over the shipped firmware's identity"
setup
printf '%s\n' ID_SERIAL=YYYYYYYYYYYY ID_VERSION=V2.0 | onu-config --store "$ONU_STORE" import
run load
check '[ $rc -eq 0 ]'
check '[ "$(sort "$ONU_ROOT/run/onu-identity" | tr "\n" " ")" = "model=TEST-1 ploam_password=00112233445566778899 serial=YYYYYYYYYYYY version=V2.0 " ]'
check '[ "$(cat "$ONU_ROOT/run/onu-identity-source")" = store ]'
# Without the shipped firmware's files, the store's alone.
: >"$T/ponid.fail"
run load
check '[ $rc -eq 0 ]'
check '[ "$(sort "$ONU_ROOT/run/onu-identity" | tr "\n" " ")" = "serial=YYYYYYYYYYYY version=V2.0 " ]'
# A save keeps them.
settings
run save
check 'stored ID_SERIAL=YYYYYYYYYYYY'
check 'stored MODE=passthrough'
teardown

echo "after a factory reset the identity is a new unit's, until one is set"
setup
mkdir -p "$ONU_ROOT/config"
: >"$ONU_ROOT/config/onu-fresh-identity"
run load
check '[ $rc -eq 0 ] && grep -qx serial=ZZZZZZZZZZZZ "$ONU_ROOT/run/onu-identity"'
echo SERIAL=YYYYYYYYYYYY | "$STORE_SCRIPT" identity 2>/dev/null
run load
check '[ $rc -eq 0 ] && grep -qx serial=YYYYYYYYYYYY "$ONU_ROOT/run/onu-identity"'
teardown

echo "a changed identity waits for the next start, the same one does not"
setup
run load
echo VERSION=V2.0 | "$STORE_SCRIPT" identity 2>/dev/null
check 'stored ID_VERSION=V2.0 && [ -e "$ONU_ROOT/run/onu-identity-waits" ]'
rm "$ONU_ROOT/run/onu-identity-waits"
echo VERSION=V2.0 | "$STORE_SCRIPT" identity 2>/dev/null
check '[ $? -eq 0 ] && [ ! -e "$ONU_ROOT/run/onu-identity-waits" ]'
teardown

echo "with no identity anywhere, load says so"
setup
: >"$T/ponid.fail"
run load
check '[ $rc -ne 0 ]'
check '[ ! -s "$ONU_ROOT/run/onu-identity" ]'
teardown

echo "a later save changes the settings"
setup
settings
run save
printf '%s\n' MODE=router WAN_VLAN=410 >"$ONU_ROOT/run/onu.conf"
run save
check '[ $rc -eq 0 ]'
check 'stored MODE=router'
check '! stored MODE=passthrough'
teardown

echo "a setting no longer in force leaves the store, and nothing else does"
setup
settings
printf '%s\n' LAN_VLAN=36 PASS_GATEWAY=192.0.2.1 >>"$ONU_ROOT/run/onu.conf"
run save
check 'stored LAN_VLAN=36'
printf '%s\n' ID_SERIAL=XXXXXXXXXXXX SYS_HOSTNAME=stick PD2_HOST=host AUTH_HASH=hash |
	onu-config --store "$ONU_STORE" import
settings
run save
check '[ $rc -eq 0 ]'
check '! onu-config --store "$ONU_STORE" list | grep -q -e "^LAN_VLAN=" -e "^PASS_GATEWAY="'
check 'stored MODE=passthrough'
check 'stored WAN_VLAN=410'
check 'stored ID_SERIAL=XXXXXXXXXXXX'
check 'stored SYS_HOSTNAME=stick'
check 'stored PD2_HOST=host'
check 'stored AUTH_HASH=hash'
check 'stored PPPOE1_USER=user@example.net'
# Without the settings in force, a save takes none of the stored ones away.
: >"$ONU_ROOT/run/onu.conf"
run save
check 'stored MODE=passthrough'
rm -f "$ONU_ROOT/run/onu.conf"
run save
check '[ $rc -eq 0 ]'
check 'stored WAN_VLAN=410'
teardown

echo "a save that changes nothing writes nothing"
setup
settings
run save
cp "$ONU_STORE" "$T/before"
run save
check '[ $rc -eq 0 ]'
check 'cmp -s "$ONU_STORE" "$T/before"'
teardown

echo "an import with a bad line writes nothing"
setup
settings
run save
cp "$ONU_STORE" "$T/before"
printf 'MODE=router\nnot a setting\n' | onu-config --store "$ONU_STORE" import 2>/dev/null
rc=$?
check '[ $rc -ne 0 ]'
check 'cmp -s "$ONU_STORE" "$T/before"'
teardown

echo "an import removes the key of a -KEY line, and refuses a bad one"
setup
settings
run save
printf -- '-WAN_VLAN\nMODE=router\n' | onu-config --store "$ONU_STORE" import
rc=$?
check '[ $rc -eq 0 ]'
check '! onu-config --store "$ONU_STORE" list | grep -q "^WAN_VLAN="'
check 'stored MODE=router'
cp "$ONU_STORE" "$T/before"
printf -- '-MODE\n-not a key\n' | onu-config --store "$ONU_STORE" import 2>/dev/null
rc=$?
check '[ $rc -ne 0 ]'
check 'cmp -s "$ONU_STORE" "$T/before"'
teardown

echo "a removed account leaves the store, and does not come back at boot"
setup
settings
run save
rm -f "$ONU_ROOT/run/onu-pppoe1"
run save
check '[ $rc -eq 0 ]'
check 'stored PPPOE1_USER='
check '! stored PPPOE1_USER=user@example.net'
rm -f "$ONU_ROOT/run/onu.conf"
run load
check '[ ! -e "$ONU_ROOT/run/onu-pppoe1" ]'
check 'grep -q -x MODE=passthrough "$ONU_ROOT/run/onu.conf"'
teardown

echo "two sessions' accounts: each to its own file for root, and one removed"
setup
settings
echo "user@example.net/ipv6 s3cret6" >"$ONU_ROOT/run/onu-pppoe2"
printf '%s\n' SESSION1_FAMILY=ipv4 SESSION2_FAMILY=ipv6 >>"$ONU_ROOT/run/onu.conf"
run save
check 'stored PPPOE2_USER=user@example.net/ipv6'
check 'stored PPPOE2_SECRET=s3cret6'
check 'stored SESSION2_FAMILY=ipv6'
rm -f "$ONU_ROOT/run/onu-pppoe1" "$ONU_ROOT/run/onu-pppoe2"
run load
check '[ "$(cat "$ONU_ROOT/run/onu-pppoe2")" = "user@example.net/ipv6 s3cret6" ]'
check '[ "$(ls -l "$ONU_ROOT/run/onu-pppoe2" | cut -c1-10)" = -rw------- ]'
rm -f "$ONU_ROOT/run/onu-pppoe2"
run save
check 'stored PPPOE2_USER='
check 'stored PPPOE1_USER=user@example.net'
teardown

echo "the single account of before becomes the first session's"
setup
printf '%s\n' ID_SERIAL=XXXXXXXXXXXX PPPOE_USER=user@example.net PPPOE_SECRET=s3cret \
	MODE=passthrough | onu-config --store "$ONU_STORE" import
run load
check '[ "$(cat "$ONU_ROOT/run/onu-pppoe1")" = "user@example.net s3cret" ]'
check '! grep -q PPPOE "$ONU_ROOT/run/onu.conf"'
run save
check 'stored PPPOE1_USER=user@example.net'
check 'stored PPPOE1_SECRET=s3cret'
check 'stored PPPOE_USER='
check '! stored PPPOE_USER=user@example.net'
rm -f "$ONU_ROOT/run/onu-pppoe1"
run load
check '[ "$(cat "$ONU_ROOT/run/onu-pppoe1")" = "user@example.net s3cret" ]'
teardown

echo "the sign-in's hash goes to the store and to a file for root"
setup
settings
run save
run auth 'pbkdf2-sha256$1000$00ff$abcd'
check '[ $rc -eq 0 ]'
check 'stored AUTH_HASH=pbkdf2-sha256\$1000\$00ff\$abcd'
check '[ "$(cat "$ONU_ROOT/run/onu-auth")" = "pbkdf2-sha256\$1000\$00ff\$abcd" ]'
check '[ "$(ls -l "$ONU_ROOT/run/onu-auth" | cut -c1-10)" = -rw------- ]'
rm -f "$ONU_ROOT/run/onu-auth" "$ONU_ROOT/run/onu.conf"
run load
check '[ "$(cat "$ONU_ROOT/run/onu-auth")" = "pbkdf2-sha256\$1000\$00ff\$abcd" ]'
check '! grep -q AUTH "$ONU_ROOT/run/onu.conf"'
cp "$ONU_STORE" "$T/before"
run auth 'not a hash'
check '[ $rc -ne 0 ]'
check 'cmp -s "$ONU_STORE" "$T/before"'
teardown

ROUNDS=$(sed -n 's/^ROUNDS=//p' "$STORE_SCRIPT")

admin_hash() {
	awk -F: '$1 == "admin" { print $2 }' "$ONU_ROOT/run/shadow"
}

echo "admin's password: none until one is set, in /run/shadow for login and ssh"
setup
run load
check '[ "$(admin_hash)" = "*" ]'
check 'grep -q -x "daemon:\*:::::::" "$ONU_ROOT/run/shadow"'
# root, the system's own name of the user 0, takes no password.
check 'grep -q -x "root:\*:19000:0:99999:7:::" "$ONU_ROOT/run/shadow"'
check '[ "$(ls -l "$ONU_ROOT/run/shadow" | cut -c1-10)" = -rw------- ]'
check '[ ! -e "$ONU_ROOT/run/onu-auth" ]'
teardown

echo "a new password is hashed into the store, /run/onu-auth and /run/shadow"
setup
printf '%s\n' 'correct horse' | "$STORE_SCRIPT" password 2>/dev/null
rc=$?
check '[ $rc -eq 0 ]'
hash=$(cat "$ONU_ROOT/run/onu-auth" 2>/dev/null)
check 'case $hash in "\$5\$rounds=$ROUNDS\$"????????????????"\$636f727265637420686f727365") true ;; *) false ;; esac'
check 'stored "AUTH_HASH=$hash"'
check '[ "$(admin_hash)" = "$hash" ]'
check '[ "$(ls -l "$ONU_ROOT/run/onu-auth" | cut -c1-10)" = -rw------- ]'
rm -f "$ONU_ROOT/run/onu-auth" "$ONU_ROOT/run/shadow"
run load
check '[ "$(cat "$ONU_ROOT/run/onu-auth")" = "$hash" ] && [ "$(admin_hash)" = "$hash" ]'
# A second one has a salt of its own.
printf '%s\n' 'correct horse' | "$STORE_SCRIPT" password 2>/dev/null
check '[ "$(cat "$ONU_ROOT/run/onu-auth")" != "$hash" ]'
# Too short, too long, or with a control character: nothing changes.
cp "$ONU_STORE" "$T/before"
cp "$ONU_ROOT/run/shadow" "$T/shadow.before"
printf '%s\n' 'short' | "$STORE_SCRIPT" password 2>/dev/null
rc=$?
check '[ $rc -ne 0 ] && cmp -s "$ONU_STORE" "$T/before"'
printf '%0129d\n' 0 | "$STORE_SCRIPT" password 2>/dev/null
rc=$?
check '[ $rc -ne 0 ] && cmp -s "$ONU_STORE" "$T/before"'
printf 'tab\tinside it\n' | "$STORE_SCRIPT" password 2>/dev/null
rc=$?
check '[ $rc -ne 0 ] && cmp -s "$ONU_STORE" "$T/before"'
check 'cmp -s "$ONU_ROOT/run/shadow" "$T/shadow.before"'
teardown

echo "the first start takes the shipped firmware's administrator's password for root's"
setup
printf 'admin_password=own secret\n' >"$T/ponid.asked"
run load
check '[ $rc -eq 0 ]'
hash=$(cat "$ONU_ROOT/run/onu-auth" 2>/dev/null)
check 'case $hash in "\$5\$rounds=$ROUNDS\$"????????????????"\$6f776e20736563726574") true ;; *) false ;; esac'
check 'stored "AUTH_HASH=$hash"'
check '[ "$(admin_hash)" = "$hash" ]'
check '[ "$(ls -l "$ONU_ROOT/run/onu-auth" | cut -c1-10)" = -rw------- ]'
# A later start takes nothing, though the shipped firmware's has changed.
printf 'admin_password=another one\n' >"$T/ponid.asked"
run load
check '[ "$(cat "$ONU_ROOT/run/onu-auth")" = "$hash" ] && [ "$(admin_hash)" = "$hash" ]'
teardown

echo "the shipped firmware's default, or a password with a control character, is not taken"
setup
printf 'admin_password=admin\n' >"$T/ponid.asked"
run load
check '[ $rc -eq 0 ] && [ ! -e "$ONU_ROOT/run/onu-auth" ] && [ "$(admin_hash)" = "*" ]'
# The first start keeps one thing: the untagged frames go to management (ADR 0023).
check '[ "$(cat "$ONU_STORE")" = SYS_SFP_PVID=4094 ]'
printf 'admin_password=tab\tinside\n' >"$T/ponid.asked"
run load
check '[ $rc -eq 0 ] && [ ! -e "$ONU_ROOT/run/onu-auth" ] && [ "$(cat "$ONU_STORE")" = SYS_SFP_PVID=4094 ]'
rm -f "$T/ponid.asked"
run load
check '[ $rc -eq 0 ] && [ ! -e "$ONU_ROOT/run/onu-auth" ] && [ "$(cat "$ONU_STORE")" = SYS_SFP_PVID=4094 ]'
teardown

echo "the first password set ends the ssh server that took keys only"
setup
# A stand-in of the server that ends by itself in 5 s: a signal ends it
# sooner, which its status tells.
sleep 5 &
ssh=$!
echo "$ssh" >"$ONU_ROOT/run/dropbear.pid"
printf '%s\n' 'correct horse' | "$STORE_SCRIPT" password 2>/dev/null
wait "$ssh"
ended=$?
check '[ $ended -gt 128 ]'
# One that already took passwords is left alone.
sleep 5 &
ssh=$!
echo "$ssh" >"$ONU_ROOT/run/dropbear.pid"
printf '%s\n' 'battery staple' | "$STORE_SCRIPT" password 2>/dev/null
check 'kill -0 "$ssh" 2>/dev/null'
kill "$ssh" 2>/dev/null
wait "$ssh" 2>/dev/null
teardown

echo "a hash of the panel's older form leaves root with keys only on ssh and no console password"
setup
run auth 'pbkdf2-sha256$1000$00ff$abcd'
check '[ "$(admin_hash)" = "*" ]'
rm -f "$ONU_ROOT/run/shadow"
run load
check '[ "$(admin_hash)" = "*" ]'
teardown

echo "without a store, load still gives the identity, and root's password is not known"
setup
rm -f "$ONU_STORE"
ONU_STORE= "$STORE_SCRIPT" load 2>/dev/null
rc=$?
check '[ $rc -eq 0 ]'
check '[ "$(cat "$ONU_ROOT/run/onu-store")" = none ]'
check 'grep -q -x serial=XXXXXXXXXXXX "$ONU_ROOT/run/onu-identity"'
check '[ "$(cat "$ONU_ROOT/run/onu-auth")" = "!" ]'
check '[ "$(ls -l "$ONU_ROOT/run/onu-auth" | cut -c1-10)" = -rw------- ]'
# No password opens the console or ssh then.
check '[ "$(admin_hash)" = "*" ]'
settings
ONU_STORE= "$STORE_SCRIPT" save 2>/dev/null
rc=$?
check '[ $rc -ne 0 ] && [ "$(cat "$ONU_ROOT/run/onu-store")" = failed ]'
teardown

echo "a store that cannot be read leaves root's password not known, not unset"
setup
printf 'AUTH_HASH=$5$rounds=1000$salt$hash\n' >"$ONU_STORE"
run load
check '[ "$(cat "$ONU_ROOT/run/onu-auth")" = "\$5\$rounds=1000\$salt\$hash" ]'
# A store over its limit is refused as a whole.
awk 'BEGIN { for (i = 0; i < 70; i++) { printf "K%03d=", i; for (j = 0; j < 1000; j++) printf "x"; print "" } }' >"$ONU_STORE"
run load
check '[ $rc -eq 0 ] && [ "$(cat "$ONU_ROOT/run/onu-auth")" = "!" ]'
check '[ "$(cat "$ONU_ROOT/run/onu-store")" = none ]'
check '[ "$(admin_hash)" = "*" ]'
# Read again, the store gives its hash back.
printf 'AUTH_HASH=$5$rounds=1000$salt$hash\n' >"$ONU_STORE"
run load
check '[ "$(cat "$ONU_ROOT/run/onu-auth")" = "\$5\$rounds=1000\$salt\$hash" ]'
# And one without a hash has none set again, with no file.
: >"$ONU_STORE"
run load
check '[ ! -e "$ONU_ROOT/run/onu-auth" ] && [ "$(admin_hash)" = "*" ]'
teardown

# The boot's own store: the partition "config", of /proc/mtd, mounted on
# /config. mountpoint and mount stand in: a mount leaves a mark in the
# directory, and fails while $T/mount.fail is there.
boot_setup() {
	setup
	mkdir -p "$ONU_ROOT/proc" "$ONU_ROOT/dev" "$ONU_ROOT/config"
	echo 'mtd4: 00010000 00001000 "config"' >"$ONU_ROOT/proc/mtd"
	printf '#!/bin/sh\n[ "$1" = -q ] && shift\n[ -e "$1/.mounted" ]\n' >"$T/bin/mountpoint"
	cat >"$T/bin/mount" <<-EOF
	#!/bin/sh
	[ -e "$T/mount.fail" ] && exit 32
	echo "\$*" >>"$T/mount.args"
	for d; do :; done
	: >"\$d/.mounted"
	EOF
	chmod +x "$T/bin/mountpoint" "$T/bin/mount"
	dd if=/dev/zero bs=1024 count=64 2>/dev/null | tr '\000' '\377' >"$T/erased"
	BOOT_STORE=$ONU_ROOT/config/open-dfp-34x-2c.conf
}

boot_load() {
	ONU_STORE= "$STORE_SCRIPT" load 2>/dev/null
	rc=$?
}

echo "at boot: the store of before goes into the file, and the partition is mounted"
boot_setup
printf '%s\n' ID_SERIAL=YYYYYYYYYYYY MODE=passthrough WAN_VLAN=410 PPPOE1_USER=user@example.net \
	PPPOE1_SECRET=s3cret AUTH_HASH=hash | mkslots "$ONU_ROOT/dev/mtd4" 0x10000
boot_load
check '[ $rc -eq 0 ]'
check 'cmp -s "$ONU_ROOT/dev/mtd4" "$T/erased"'
check 'grep -q -x "\-t jffs2 -o ro,nosuid,nodev,noexec mtd:config $ONU_ROOT/config" "$T/mount.args"'
check 'onu-config --store "$BOOT_STORE" list | grep -q -x MODE=passthrough'
check 'onu-config --store "$BOOT_STORE" list | grep -q -x ID_SERIAL=YYYYYYYYYYYY'
check '[ "$(ls -l "$BOOT_STORE" | cut -c1-10)" = -rw------- ]'
check '[ ! -e "$ONU_ROOT/run/onu-store.before" ]'
check '[ "$(cat "$ONU_ROOT/run/onu.conf" | tr "\n" " ")" = "MODE=passthrough WAN_VLAN=410 " ]'
check '[ "$(cat "$ONU_ROOT/run/onu-pppoe1")" = "user@example.net s3cret" ]'
check '[ "$(cat "$ONU_ROOT/run/onu-auth")" = hash ]'
check 'grep -q -x serial=YYYYYYYYYYYY "$ONU_ROOT/run/onu-identity"'
check 'grep -q -x model=TEST-1 "$ONU_ROOT/run/onu-identity"'
check '[ "$(cat "$ONU_ROOT/run/onu-store")" = loaded ]'
# The next boot mounts the partition as it is, and finds the file.
rm -f "$ONU_ROOT/config/.mounted" "$ONU_ROOT/run/onu.conf" "$T/mount.args"
boot_load
check '[ $rc -eq 0 ] && [ "$(wc -l <"$T/mount.args")" -eq 1 ]'
check 'grep -q -x MODE=passthrough "$ONU_ROOT/run/onu.conf"'
# A save writes the file.
printf '%s\n' MODE=router >"$ONU_ROOT/run/onu.conf"
ONU_STORE= "$STORE_SCRIPT" save 2>/dev/null
check 'onu-config --store "$BOOT_STORE" list | grep -q -x MODE=router'
teardown

echo "at boot: a partition without the store of before is mounted as it is"
boot_setup
printf 'not a store of before' >"$ONU_ROOT/dev/mtd4"
dd if=/dev/zero bs=1024 count=63 2>/dev/null >>"$ONU_ROOT/dev/mtd4"
cp "$ONU_ROOT/dev/mtd4" "$T/before"
boot_load
check '[ $rc -eq 0 ] && [ "$(cat "$ONU_ROOT/run/onu-store")" = defaults ]'
check 'cmp -s "$ONU_ROOT/dev/mtd4" "$T/before"'
check '[ -e "$ONU_ROOT/config/.mounted" ]'
check 'grep -q -x serial=XXXXXXXXXXXX "$ONU_ROOT/run/onu-identity"'
# erase-slots refuses it.
onu-config erase-slots "$ONU_ROOT/dev/mtd4" 2>/dev/null
rc=$?
check '[ $rc -eq 3 ] && cmp -s "$ONU_ROOT/dev/mtd4" "$T/before"'
teardown

# The V2802RH: the shipped firmware's data in the partition osk, and a flash
# that never held this system.
vsol_setup() {
	boot_setup
	echo 'mtd5: 00020000 00001000 "osk"' >>"$ONU_ROOT/proc/mtd"
	echo '/dev/root / squashfs ro 0 0' >"$ONU_ROOT/proc/mounts"
	echo shipped >"$ONU_ROOT/dev/mtd5"
	cp "$T/erased" "$ONU_ROOT/dev/mtd4"
	printf '#!/bin/sh\necho "$*" >>"%s/erase.args"\n' "$T" >"$T/bin/flash_erase"
	chmod +x "$T/bin/flash_erase"
}
# As a restart leaves it: the partition is mounted anew.
vsol_boot() {
	rm -f "$ONU_ROOT/config/.mounted" "$ONU_ROOT/run/onu.conf"
	boot_load
}

echo "at boot of a V2802RH: another firmware's data in the partition is erased"
vsol_setup
vsol_boot
check '[ ! -e "$T/erase.args" ]'
printf 'another firmware' | cat - "$T/erased" | head -c 65536 >"$ONU_ROOT/dev/mtd4"
vsol_boot
check 'grep -q -x -e "-q $ONU_ROOT/dev/mtd4 0 0" "$T/erase.args"'
rm -f "$T/erase.args"
printf '\031\205\040\003' | cat - "$T/erased" | head -c 65536 >"$ONU_ROOT/dev/mtd4"
vsol_boot
check '[ ! -e "$T/erase.args" ]'
teardown

echo "at boot of a V2802RH: the settings stay, until the shipped firmware ran"
vsol_setup
vsol_boot
check '[ $rc -eq 0 ] && [ -s "$ONU_ROOT/config/onu-shipped-sum" ]'
printf '%s\n' MODE=router >"$ONU_ROOT/run/onu.conf"
ONU_STORE= "$STORE_SCRIPT" save 2>/dev/null
vsol_boot
check 'grep -q -x MODE=router "$ONU_ROOT/run/onu.conf"'
echo "shipped, changed" >"$ONU_ROOT/dev/mtd5"
vsol_boot
check '[ $rc -eq 0 ] && ! grep -q MODE=router "$ONU_ROOT/run/onu.conf"'
check '[ ! -e "$BOOT_STORE" ]'
vsol_boot
check '[ $rc -eq 0 ]'
teardown

echo "at boot: a partition that cannot be mounted leaves no store, and the identity"
boot_setup
cp "$T/erased" "$ONU_ROOT/dev/mtd4"
: >"$T/mount.fail"
boot_load
check '[ $rc -eq 0 ] && [ "$(cat "$ONU_ROOT/run/onu-store")" = none ]'
check 'grep -q -x serial=XXXXXXXXXXXX "$ONU_ROOT/run/onu-identity"'
teardown

echo "at boot: when the store of before cannot be mounted after its erase, it stays in /run"
boot_setup
printf '%s\n' MODE=passthrough | mkslots "$ONU_ROOT/dev/mtd4" 0x10000
: >"$T/mount.fail"
boot_load
check '[ "$(cat "$ONU_ROOT/run/onu-store.before")" = MODE=passthrough ]'
check '[ "$(ls -l "$ONU_ROOT/run/onu-store.before" | cut -c1-10)" = -rw------- ]'
check '[ "$(cat "$ONU_ROOT/run/onu-store")" = none ]'
teardown

echo "the panel's key: made once, kept in the store, back at boot, never a setting"
setup
run tls
check '[ $rc -eq 0 ]'
key=$(cat "$ONU_ROOT/run/onu-tls-key" 2>/dev/null)
check 'echo "$key" | grep -q -x "[0-9a-f]\{64\}"'
check '[ "$(ls -l "$ONU_ROOT/run/onu-tls-key" | cut -c1-10)" = -rw------- ]'
check 'stored "TLS_KEY=$key"'
run tls
check '[ $rc -eq 0 ] && [ "$(cat "$ONU_ROOT/run/onu-tls-key")" = "$key" ]'
rm -f "$ONU_ROOT/run/onu-tls-key"
run load
check '[ "$(cat "$ONU_ROOT/run/onu-tls-key")" = "$key" ]'
check '[ "$(ls -l "$ONU_ROOT/run/onu-tls-key" | cut -c1-10)" = -rw------- ]'
check '! grep -q "^TLS_" "$ONU_ROOT/run/onu.conf" 2>/dev/null'
settings
run save
check '[ $rc -eq 0 ] && stored "TLS_KEY=$key" && stored MODE=passthrough'
# The order of the curve is no key; neither is 0: a new one replaces it.
echo ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551 >"$ONU_ROOT/run/onu-tls-key"
run tls
new=$(cat "$ONU_ROOT/run/onu-tls-key")
check '[ $rc -eq 0 ] && [ "$new" != ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551 ]'
check 'stored "TLS_KEY=$new" && ! stored "TLS_KEY=$key"'
printf '%064d\n' 0 >"$ONU_ROOT/run/onu-tls-key"
run tls
check '[ $rc -eq 0 ] && [ "$(cat "$ONU_ROOT/run/onu-tls-key")" != "$(printf %064d 0)" ]'
# A store that lost the key takes the file of before away at boot.
onu-config --store "$ONU_STORE" unset TLS_KEY
run load
check '[ ! -e "$ONU_ROOT/run/onu-tls-key" ]'
teardown

echo "without a store, the panel's key lasts until the next start"
setup
rm -f "$ONU_STORE"
ONU_STORE= "$STORE_SCRIPT" tls 2>"$T/err"
rc=$?
check '[ $rc -eq 0 ] && grep -q -x "[0-9a-f]\{64\}" "$ONU_ROOT/run/onu-tls-key"'
check 'grep -q "not kept: no store" "$T/err"'
teardown

hexof() {
	od -An -v -tx1 "$1" | tr -d ' \n'
}

echo "the ssh host key: made once, kept in the store, back at boot, never a setting"
setup
run ssh
key=$ONU_ROOT/run/dropbear/host_key
check '[ $rc -eq 0 ] && [ -s "$key" ]'
check '[ "$(ls -l "$key" | cut -c1-10)" = -rw------- ]'
hex=$(hexof "$key")
check 'echo "$hex" | grep -q "^000000[0-9a-f]*00[0-9a-f]*ff$"' 
check '[ "$(cat "$ONU_ROOT/run/onu-ssh-key")" = "$hex" ]'
check '[ "$(ls -l "$ONU_ROOT/run/onu-ssh-key" | cut -c1-10)" = -rw------- ]'
check 'stored "SSH_HOST_KEY=$hex"'
# The key comes back from the store at boot, byte for byte, NUL included.
rm -f "$key" "$ONU_ROOT/run/onu-ssh-key"
run load
check '[ "$(cat "$ONU_ROOT/run/onu-ssh-key")" = "$hex" ]'
check '! grep -q "^SSH_" "$ONU_ROOT/run/onu.conf" 2>/dev/null'
run ssh
check '[ $rc -eq 0 ] && [ "$(hexof "$key")" = "$hex" ]'
check '[ "$(wc -l <"$T/keys.made")" -eq 1 ]'
settings
run save
check '[ $rc -eq 0 ] && stored "SSH_HOST_KEY=$hex" && stored MODE=passthrough'
# A key the server cannot read is replaced by a new one, kept instead.
echo 00ff >"$ONU_ROOT/run/onu-ssh-key"
run ssh
new=$(hexof "$key")
check '[ $rc -eq 0 ] && [ "$new" != "$hex" ] && [ "$new" != 00ff ]'
check 'stored "SSH_HOST_KEY=$new" && ! stored "SSH_HOST_KEY=$hex"'
check '[ "$(wc -l <"$T/keys.made")" -eq 2 ]'
echo not-hex >"$ONU_ROOT/run/onu-ssh-key"
run ssh
check '[ $rc -eq 0 ] && [ "$(wc -l <"$T/keys.made")" -eq 3 ]'
teardown

echo "without a store, the ssh host key lasts until the next start"
setup
rm -f "$ONU_STORE"
ONU_STORE= "$STORE_SCRIPT" ssh 2>"$T/err"
rc=$?
check '[ $rc -eq 0 ] && [ -s "$ONU_ROOT/run/dropbear/host_key" ]'
check 'grep -q "not kept: no store" "$T/err"'
teardown

echo "the token of scripts: none until a person makes one, then kept in the store"
setup
out=$("$STORE_SCRIPT" token 2>/dev/null)
rc=$?
check '[ $rc -eq 1 ] && [ -z "$out" ]'
out=$("$STORE_SCRIPT" token new 2>/dev/null)
rc=$?
check '[ $rc -eq 0 ] && echo "$out" | grep -q -x "[0-9a-f]\{64\}"'
token=$out
check '[ "$(cat "$ONU_ROOT/run/onu-pond-token")" = "$token" ]'
check '[ "$(ls -l "$ONU_ROOT/run/onu-pond-token" | cut -c1-10)" = -rw------- ]'
check 'stored "POND_TOKEN=$token"'
check '[ "$("$STORE_SCRIPT" token)" = "$token" ]'
# The status daemon's directory is not there yet: nothing is made in it.
check '[ ! -e "$ONU_ROOT/run/pond" ]'
# A new token takes the old one's place, in the store too.
out=$("$STORE_SCRIPT" token new 2>/dev/null)
check '[ "$out" != "$token" ] && stored "POND_TOKEN=$out" && ! stored "POND_TOKEN=$token"'
check '[ "$(onu-config --store "$ONU_STORE" list | grep -c "^POND_TOKEN=")" -eq 1 ]'
teardown

echo "the token of scripts is handed to the status daemon whole, for its account alone"
setup
mkdir -p "$ONU_ROOT/run/pond"
token=$("$STORE_SCRIPT" token new 2>/dev/null)
check '[ "$(cat "$ONU_ROOT/run/pond/token")" = "$token" ]'
check '[ "$(ls -l "$ONU_ROOT/run/pond/token" | cut -c1-10)" = -r-------- ]'
check 'grep -q "^chown pond:pond .*/run/pond/token.new$" "$T/chown.log"'
check '[ ! -e "$ONU_ROOT/run/pond/token.new" ]'
# After a restart of the stick: load brings the token back, install hands it on.
rm -rf "$ONU_ROOT/run/pond" "$ONU_ROOT/run/onu-pond-token"
run load
check '[ "$(cat "$ONU_ROOT/run/onu-pond-token")" = "$token" ]'
check '! grep -q "^POND_" "$ONU_ROOT/run/onu.conf" 2>/dev/null'
check '[ ! -e "$ONU_ROOT/run/pond" ]'
mkdir -p "$ONU_ROOT/run/pond"
run token install
check '[ $rc -eq 0 ] && [ "$(cat "$ONU_ROOT/run/pond/token")" = "$token" ]'
# A save of the settings keeps the token, and the token is no setting.
settings
run save
check '[ $rc -eq 0 ] && stored "POND_TOKEN=$token" && stored MODE=passthrough'
check '! grep -q "^POND_" "$ONU_ROOT/run/onu.conf"'
teardown

echo "the token of scripts is taken away by off, and what is no token is none"
setup
mkdir -p "$ONU_ROOT/run/pond"
token=$("$STORE_SCRIPT" token new 2>/dev/null)
run token off
check '[ $rc -eq 0 ] && ! stored "POND_TOKEN=$token"'
check '[ ! -e "$ONU_ROOT/run/onu-pond-token" ] && [ ! -e "$ONU_ROOT/run/pond/token" ]'
run token
check '[ $rc -eq 1 ]'
run token off
check '[ $rc -eq 0 ]'
# A value of the store that is no token is none, whatever is in /run.
echo "POND_TOKEN=short" | onu-config --store "$ONU_STORE" import
echo oldtoken >"$ONU_ROOT/run/pond/token"
run load
run token install
check '[ ! -e "$ONU_ROOT/run/pond/token" ]'
run token
check '[ $rc -eq 1 ]'
run token bogus
check '[ $rc -eq 2 ]'
teardown

echo "without a store, the token of scripts lasts until the next start"
setup
rm -f "$ONU_STORE"
out=$(ONU_STORE= "$STORE_SCRIPT" token new 2>"$T/err")
rc=$?
check '[ $rc -eq 0 ] && echo "$out" | grep -q -x "[0-9a-f]\{64\}"'
check '[ "$(cat "$ONU_ROOT/run/onu-pond-token")" = "$out" ]'
check 'grep -q "not kept: no store" "$T/err"'
teardown

echo "changes at once each keep their key: one at a time, under the store's lock"
setup
i=1
while [ $i -le 24 ]; do
	echo "SYS_TEST$i=$i" | onu-config --store "$ONU_STORE" import &
	i=$((i + 1))
done
wait
check '[ "$(onu-config --store "$ONU_STORE" list | grep -c "^SYS_TEST")" -eq 24 ]'
check '[ ! -e "$ONU_STORE.new" ]'
teardown

echo "a change waits while another holds the store's lock, which needs no file lock"
setup
# The stick's kernel has no file locks (CONFIG_FILE_LOCKING): a flock() there
# fails, and with it every change of the store.
check '! grep -aq flock "$BUILD/onu-config"'
python3 -c '
import socket, sys, time
s = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
s.bind("\0onu-config:" + sys.argv[1])
open(sys.argv[2], "w").close()
time.sleep(1)
' "$T" "$T/held" &
holder=$!
while [ ! -e "$T/held" ]; do sleep 0.05; done
start=$(date +%s%N)
echo "SYS_WAITED=1" | onu-config --store "$ONU_STORE" import
rc=$?
end=$(date +%s%N)
wait $holder
check '[ $rc -eq 0 ]'
check '[ $(((end - start) / 1000000)) -ge 500 ]'
check '[ "$(onu-config --store "$ONU_STORE" get SYS_WAITED)" = 1 ]'
teardown

echo "test_onu_config: $checks checks, $failures failed"
[ "$failures" -eq 0 ]
