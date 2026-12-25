#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 Paweł Phan <szop.hektar_1w@icloud.com>
#
# Tests of scripts/onu-pvid, with stand-ins for onu-nl and onu-config, which
# log what they are asked to do, and logger.

set -u
HERE=$(cd "$(dirname "$0")/.." && pwd)
PVID=$HERE/scripts/onu-pvid
CHANGE=$HERE/scripts/onu-change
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
	export ONU_ROOT=$T/root TRIAL_LIMIT=60 LOG=$T/log
	mkdir -p "$ONU_ROOT/run" "$ONU_ROOT/proc/net/vlan" "$T/bin"
	: >"$LOG"
	echo "1000.50 900.00" >"$ONU_ROOT/proc/uptime"
	printf 'VLAN=4094\nADDRESS=198.51.100.2/30\nIFACE=mgmt\n' >"$ONU_ROOT/run/onu-mgmt"
	printf 'VLAN Dev name\t | VLAN ID\nName-Type: VLAN_NAME_TYPE_RAW_PLUS_VID_NO_PAD\nmgmt           | 4094  | eth0\nlan10          | 10  | eth0\n' \
		>"$ONU_ROOT/proc/net/vlan/config"
	printf '#!/bin/sh\necho "onu-nl $*" >>"%s"\n[ -e "%s/nl.fail" ] && [ "$2" = add ] && exit 1\nexit 0\n' \
		"$LOG" "$T" >"$T/bin/onu-nl"
	printf '#!/bin/sh\n[ "$1" = system ] && cat >>"%s/stored"\n' "$T" >"$T/bin/onu-config"
	printf '#!/bin/sh\nexit 0\n' >"$T/bin/logger"
	printf '#!/bin/sh\necho "$*" >>"%s/arping"\n' "$T" >"$T/bin/arping"
	chmod +x "$T/bin"/*
	PATH=$T/bin:$PATH
}

teardown() {
	rm -rf "$T"
}

run() {
	out=$("$PVID" "$@" 2>/dev/null)
	rc=$?
}

logged() {
	grep -q -x -F -- "$1" "$LOG"
}

state() {
	sed -n 's/^PVID=//p' "$ONU_ROOT/run/onu-pvid"
}

echo "at boot: the management VLAN's PVID, and the store's waits"
setup
run apply
check '[ $rc -eq 0 ] && [ "$(state)" = 4094 ] && logged "onu-nl filter add eth0 pref 3 untagged hw trap"'
: >"$LOG"
echo SFP_PVID=1 >"$ONU_ROOT/run/onu-system"
run apply
check '[ $rc -eq 0 ] && [ "$(state)" = 4094 ] && logged "onu-nl filter add eth0 pref 3 untagged hw trap"'
check 'logged "onu-nl filter del eth0 pref 3" && logged "onu-nl filter del eth0 egress pref 3"'
check 'grep -qx PVID=1 "$ONU_ROOT/run/onu-pvid-next"'
run status
check 'echo "$out" | grep -qx PVID=1'
: >"$LOG"
echo SFP_PVID=4094 >"$ONU_ROOT/run/onu-system"
run apply
check '[ $rc -eq 0 ] && [ "$(state)" = 4094 ] && [ ! -e "$ONU_ROOT/run/onu-pvid-next" ]'
check 'logged "onu-nl filter add eth0 pref 4 untagged sw push 4094"'
check 'logged "onu-nl filter add eth0 pref 5 vlan 0 sw modify 4094"'
check 'logged "onu-nl filter add eth0 egress pref 3 vlan 4094 sw pop"'
check 'logged "onu-nl filter add eth0 pref 3 untagged hw trap"'
# The software's rules come before the switch's trap, and the trap goes first.
check '[ "$(grep -n "sw push" "$LOG" | cut -d: -f1)" -lt "$(grep -n "hw trap" "$LOG" | cut -d: -f1)" ]'
check '[ "$(grep -n "del eth0 pref 3" "$LOG" | cut -d: -f1)" -lt "$(grep -n "del eth0 pref 4" "$LOG" | cut -d: -f1)" ]'
run status
check '[ "$out" = "$(printf "PVID=4094\nAUTO=on\nAUTO_STATE=\nAUTO_VLANS=\nFOUND=")" ]'
echo SFP_PVID=x >"$ONU_ROOT/run/onu-system"
run apply
check '[ "$(state)" = 4094 ]'
teardown

echo "a VLAN device of the stick's on eth0 is its own; a service's VLAN is omcid's"
setup
run set 10
check '[ $rc -eq 0 ] && [ "$(state)" = 10 ] && logged "onu-nl filter add eth0 pref 4 untagged sw push 10"'
check 'grep -qx SFP_PVID=10 "$T/stored"'
: >"$LOG"
run set 35
check '[ $rc -eq 0 ] && [ "$(state)" = 35 ] && ! grep -q " untagged " "$LOG"'
# The management address answers untagged all the same, and nothing else does.
check 'logged "onu-nl filter add eth0 pref 4 dst 198.51.100.2 sw push 4094"'
check 'logged "onu-nl filter add eth0 pref 5 arp 198.51.100.2 sw push 4094"'
check 'logged "onu-nl filter add eth0 egress pref 3 vlan 4094 sw pop"'
check 'logged "onu-nl filter add eth0 pref 3 dst 198.51.100.2 hw trap"'
check '[ "$(grep -c "filter add" "$LOG")" -eq 4 ]'
check '[ "$(grep -n "sw push" "$LOG" | tail -n 1 | cut -d: -f1)" -lt "$(grep -n "hw trap" "$LOG" | cut -d: -f1)" ]'
: >"$LOG"
run set 1
check '[ $rc -eq 0 ] && logged "onu-nl filter add eth0 pref 3 dst 198.51.100.2 hw trap"'
check 'logged "onu-nl filter add eth0 pref 5 arp 198.51.100.2 sw push 4094"'
run set 35
run set 0
check '[ $rc -eq 2 ] && [ "$(state)" = 35 ]'
run set 4095
check '[ $rc -eq 2 ]'
teardown

echo "a PVID on trial, kept or gone back"
setup
run set 1
rm "$T/stored"
run try 4094
check '[ $rc -eq 0 ] && [ "$(state)" = 4094 ] && [ -e "$ONU_ROOT/run/onu-trial.d/pvid" ]'
check 'grep -qx UNTIL=1060 "$ONU_ROOT/run/onu-trial.d/pvid" && grep -qx PREVIOUS=1 "$ONU_ROOT/run/onu-trial.d/pvid"'
run status
check 'echo "$out" | grep -qx TRIAL_PVID=4094 && echo "$out" | grep -qx TRIAL_PREVIOUS=1 && echo "$out" | grep -qx TRIAL_UNTIL=1060'
run try 35
check '[ $rc -eq 1 ]'
run keep
check '[ $rc -eq 0 ] && [ ! -e "$ONU_ROOT/run/onu-trial.d/pvid" ] && grep -qx SFP_PVID=4094 "$T/stored"'
run try 1
run revert
check '[ $rc -eq 0 ] && [ "$(state)" = 4094 ] && [ ! -e "$ONU_ROOT/run/onu-trial.d/pvid" ]'
check '[ "$(grep -c SFP_PVID= "$T/stored")" -eq 1 ]'
# Not kept in time: the keeper of the deadlines takes it back.
ln -s "$PVID" "$T/bin/onu-pvid"
run try 35
echo "1061.00 950.00" >"$ONU_ROOT/proc/uptime"
"$CHANGE" expire 2>/dev/null
check '[ "$(state)" = 4094 ] && [ ! -e "$ONU_ROOT/run/onu-trial.d/pvid" ]'
# The same PVID is no trial.
run try 4094
check '[ $rc -eq 0 ] && [ ! -e "$ONU_ROOT/run/onu-trial.d/pvid" ]'
teardown

echo "a trial whose rules the switch refuses goes back at once"
setup
run set 35
touch "$T/nl.fail"
run try 4094
check '[ $rc -ne 0 ] && [ "$(state)" = 35 ] && [ ! -e "$ONU_ROOT/run/onu-trial.d/pvid" ]'
teardown

# The search, at a clock of the test's: each sleep is a step, after which
# $T/world says what the operator, the router and a person did.
follow_setup() {
	setup
	mkdir -p "$ONU_ROOT/run/omcid"
	echo bridge >"$ONU_ROOT/run/omcid.mode"
	echo 0 >"$T/step"
	: >"$T/world"
	: >"$T/fdb"
	printf '1\n3\n4\n5\n1000\n' >"$T/prefs"
	: >"$T/history"
	# The store: the system's keys, the last value of each.
	cat >"$T/bin/onu-config" <<-EOS
		#!/bin/sh
		[ "\$1" = system ] || exit 1
		cat >>"$T/stored"
		awk -F= '{ v[\$1] = \$0 } END { for (k in v) print v[k] }' "$T/stored" >"$ONU_ROOT/run/onu-system"
	EOS
	cat >"$T/bin/onu-nl" <<-EOS
		#!/bin/sh
		echo "\$*" >>"$T/nl"
		[ "\$1" = fdb ] && cat "$T/fdb"
		[ "\$1 \$2" = "filter prefs" ] && cat "$T/prefs"
		exit 0
	EOS
	cat >"$T/bin/sleep" <<-EOS
		#!/bin/sh
		step=\$((\$(cat "$T/step") + 1))
		echo \$step >"$T/step"
		pvid=\$(sed -n 's/^PVID=//p' "$ONU_ROOT/run/onu-pvid")
		[ "\$pvid" = "\$(tail -n 1 "$T/history")" ] || echo "\$pvid" >>"$T/history"
		. "$T/world"
		[ \$step -lt "\$(cat "$T/end")" ] || kill \$PPID
	EOS
	chmod +x "$T/bin"/*
}

# Run the search anew, from step $1 to step $2 of the world.
follow_from() {
	echo "$1" >"$T/step"
	: >"$T/history"
	follow "$2"
}

# Run the search up to step $1.
follow() {
	echo "$1" >"$T/end"
	"$PVID" follow >/dev/null 2>&1
}

says() {
	"$PVID" status 2>/dev/null | grep -qx -- "$1"
}

history() {
	tr '\n' ' ' <"$T/history"
}

echo "the host is told the management address's MAC address at each look"
pause=$(command -v sleep)
follow_setup
run set 744
follow 4
"$pause" 1
check '[ "$(grep -c -x -- "-U -c 1 -w 1 -I mgmt 198.51.100.2" "$T/arping")" -ge 3 ]'
# An untagged network of the stick's own has the untagged frames: not then.
: >"$ONU_ROOT/run/onu-pvid-hgu"
: >"$T/arping"
follow_from 0 4
"$pause" 1
check '[ ! -s "$T/arping" ]'
# But one that has taken the management address is told on the port itself.
: >"$ONU_ROOT/run/onu-mgmt-suppressed"
follow_from 0 4
"$pause" 1
check '[ "$(grep -c -x -- "-U -c 1 -w 1 -I eth0 198.51.100.2" "$T/arping")" -ge 3 ]'
teardown

echo "rules that went missing are set again, once two looks agree"
follow_setup
run set 744
echo "744 1022" >"$ONU_ROOT/run/omcid/gem-vlans"
: >"$T/nl"
follow 6
check '! grep -q "filter add" "$T/nl"'
# Gone at one look only: another onu-pvid was setting them.
echo 'case $step in 2) echo 1 >"${ONU_ROOT%/root}/prefs" ;; 3) printf "3\n4\n5\n" >"${ONU_ROOT%/root}/prefs" ;; esac' >"$T/world"
follow_from 0 6
check '! grep -q "filter add" "$T/nl"'
echo 'case $step in 2) printf "1\n4\n5\n" >"${ONU_ROOT%/root}/prefs" ;; 4) printf "3\n4\n5\n" >"${ONU_ROOT%/root}/prefs" ;; esac' >"$T/world"
follow_from 0 8
check '[ "$(grep -c "filter add eth0 pref 3 dst 198.51.100.2 hw trap" "$T/nl")" -eq 1 ]'
check 'grep -q "filter add eth0 pref 5 arp 198.51.100.2 sw push 4094" "$T/nl"'
check '[ "$(state)" = 744 ]'
# As long as they are missing, it goes on.
: >"$T/nl"
: >"$T/prefs"
: >"$T/world"
follow_from 0 6
check '[ "$(grep -c "filter add eth0 pref 3 dst" "$T/nl")" -ge 3 ]'
teardown

echo "the search: the operator's only VLAN is the PVID, and follows the operator"
follow_setup
run apply
echo "500 1022" >"$ONU_ROOT/run/omcid/gem-vlans"
follow 5
check '[ "$(state)" = 500 ] && [ ! -e "$T/stored" ]'
check 'says AUTO=on && says AUTO_STATE=set && says AUTO_VLANS=500'
# Once it has held for a while it is in the store, written once.
follow_from 0 126
check 'grep -qx SFP_PVID=500 "$T/stored" && grep -qx SFP_PVID_AUTO=on "$T/stored" && [ "$(grep -c SFP_PVID= "$T/stored")" -eq 1 ]'
# The operator moves the service; for a while there is none, which changes nothing.
cat >"$T/world" <<'EOS'
case $step in
3) : >"$ONU_ROOT/run/omcid/gem-vlans" ;;
10) echo "812 1022" >"$ONU_ROOT/run/omcid/gem-vlans" ;;
esac
EOS
follow_from 0 16
check '[ "$(history)" = "500 812 " ]'
teardown

# How operators set up their lines: name, the VLANs of the GEM ports (tv for a
# multicast one), the voice service's, the translations of the host's side,
# and what the PVID becomes; pass stays as on a new stick, for a person to set.
echo "the search: how operators set up their lines"
while IFS='|' read -r name gem voice xlate want; do
	[ -n "$name" ] || continue
	follow_setup
	run apply
	for v in $gem; do
		case $v in
		*tv) echo "${v%tv} 1000 tv" ;;
		*) echo "$v $((1000 + v % 1000))" ;;
		esac
	done >"$ONU_ROOT/run/omcid/gem-vlans"
	for v in $voice; do echo "$v $v"; done >"$ONU_ROOT/run/omcid/voice-vlans"
	for v in $xlate; do echo "${v%-*} ${v#*-}"; done >"$ONU_ROOT/run/omcid/xlate"
	follow 5
	if [ "$want" = pass ]; then
		check ': "$name"; [ "$(state)" = 4094 ] && [ "$(history)" = "4094 " ]'
	else
		check ': "$name"; [ "$(state)" = "$want" ]'
	fi
	teardown
done <<'EOS'
Airtel, internet and voice|100 660|660||100
Airtel, voice not told apart|100 660|||pass
Airtel, voice alone|660|660||pass
Jio, internet and voice|406 1015|406||1015
Jio, voice not told apart|406 1015|||pass
Microscan, internet alone|744|||744
Deutsche Telekom, internet alone|7|||7
KPN, internet, television and voice|4tv 6 7|7||6
Movistar, internet, television and voice|2tv 3 6|3||6
Orange, internet and television|832 838 840tv|||pass
TIM, internet alone|835|||835
Openreach, internet alone|101|||101
one VLAN for everything, television in it|50tv|||50
one VLAN for everything, voice told as its own|50|50||pass
two internet services|10 20|||pass
BSNL, one area|1203|||1203
BSNL, another area|87|||87
MTNL, any VLAN|2901|||2901
Excitel, any VLAN|1540|||1540
Tata Play Fiber, any VLAN, and voice|733 1800|1800||733
no VLAN, untagged|0|||1
no VLAN, television besides|0 0tv|||1
no VLAN, voice in one|0 660|660|660-660|1
every VLAN passed, internet by a rule|0||35-1500|35
management's VLAN besides|200 4094|||200
translated from the host's 35|500||35-500|35
translated, with voice|500 600|600|35-500 600-600|35
on untagged frames, no VLAN on the GEM ports|||600-600|600
nothing set up yet||||pass
EOS

echo "the search: with the untagged frames the operator's, the management address still answers"
follow_setup
run apply
echo "0 1000" >"$ONU_ROOT/run/omcid/gem-vlans"
follow 5
check '[ "$(state)" = 1 ] && says AUTO_STATE=untagged && says AUTO_VLANS=1'
check 'grep -qx "filter add eth0 pref 3 dst 198.51.100.2 hw trap" "$T/nl"'
check 'grep -qx "filter add eth0 pref 5 arp 198.51.100.2 sw push 4094" "$T/nl"'
teardown

echo "the search: a second VLAN soon after the first, and long after"
follow_setup
run apply
echo "660 1" >"$ONU_ROOT/run/omcid/gem-vlans"
echo '[ $step = 8 ] && echo "100 2" >>"$ONU_ROOT/run/omcid/gem-vlans"' >"$T/world"
follow 14
check '[ "$(history)" = "4094 660 4094 " ] && says AUTO_STATE=several && says "AUTO_VLANS=100 660"'
teardown
follow_setup
run apply
printf 'SFP_PVID=100\nSFP_PVID_AUTO=on\n' >"$ONU_ROOT/run/onu-system"
run apply
printf '100 1\n300 2\n' >"$ONU_ROOT/run/omcid/gem-vlans"
follow 6
check '[ "$(history)" = "4094 100 " ] || [ "$(history)" = "100 " ]'
check '[ "$(state)" = 100 ] && says AUTO_STATE=set'
# It goes, and two others are left.
printf '300 1\n400 2\n' >"$ONU_ROOT/run/omcid/gem-vlans"
follow_from 0 6
check '[ "$(state)" = 4094 ] && grep -qx SFP_PVID=4094 "$ONU_ROOT/run/onu-system" && says AUTO=on'
teardown

echo "the search: of several VLANs, the only one where a PPPoE server answers"
# A stand-in for pppoed: a server answers on the interfaces in $T/servers.
servers() {
	printf '%s\n' "$@" >"$T/servers"
	printf '#!/bin/sh\necho "$*" >>"%s/asked"\ngrep -q -x -- "$4" "%s/servers"\n' "$T" "$T" >"$T/bin/pppoed"
	chmod +x "$T/bin/pppoed"
	mkdir -p "$ONU_ROOT/sys/class/net/eth0"
	echo 00:00:5e:00:53:10 >"$ONU_ROOT/sys/class/net/eth0/address"
}
follow_setup
run apply
printf '100 1036\n660 1037\n' >"$ONU_ROOT/run/omcid/gem-vlans"
servers ask100
follow 8
check '[ "$(state)" = 100 ] && [ "$(history)" = "4094 100 " ]'
check 'says AUTO_STATE=set && says "AUTO_VLANS=100 660"'
check '[ "$(cat "$T/asked")" = "$(printf "discover -O -i ask100 -n 2 -t 1500\ndiscover -O -i ask660 -n 2 -t 1500")" ]'
check 'grep -qx "link add vlan gem1036 ask100 100" "$T/nl" && grep -qx "link add vlan gem1037 ask660 660" "$T/nl"'
# Its address is the host link's, as a locally administered one.
base=$(cat "$ONU_ROOT/sys/class/net/eth0/address")
check 'grep -qx "link set ask100 mtu 1500 address 02:${base#*:}" "$T/nl"'
check '[ "$(grep -c "link del ask100" "$T/nl")" -eq 2 ]'
# Once it has held for a while it is in the store.
follow_from 0 130
check 'says AUTO_STATE=set && grep -qx SFP_PVID=100 "$ONU_ROOT/run/onu-system"'
teardown
# Both answer, or none: a person chooses, and the first case is not asked again.
follow_setup
run apply
printf '10 1036\n20 1037\n' >"$ONU_ROOT/run/omcid/gem-vlans"
servers ask10 ask20
follow 80
check '[ "$(state)" = 4094 ] && says AUTO_STATE=several && [ "$(wc -l <"$T/asked")" -eq 2 ]'
teardown
follow_setup
run apply
printf '10 1036\n20 1037\n' >"$ONU_ROOT/run/omcid/gem-vlans"
servers none
follow 40
check '[ "$(state)" = 4094 ] && says AUTO_STATE=several && [ "$(wc -l <"$T/asked")" -eq 2 ]'
follow_from 0 70
check '[ "$(wc -l <"$T/asked")" -eq 6 ]'
teardown
# The VLAN on the fibre is another than the host's, on a port that passes all.
follow_setup
run apply
echo "0 1036" >"$ONU_ROOT/run/omcid/gem-vlans"
printf '35 500\n36 600\n' >"$ONU_ROOT/run/omcid/xlate"
servers ask600
follow 8
check '[ "$(state)" = 36 ] && grep -qx "link add vlan gem1036 ask600 600" "$T/nl"'
teardown
# The router tags the VLAN that answers: it is left alone.
follow_setup
run apply
printf '100 1036\n660 1037\n' >"$ONU_ROOT/run/omcid/gem-vlans"
echo "100 00:00:5e:00:53:01 learned" >"$T/fdb"
servers ask100
follow 8
check '[ "$(state)" = 4094 ] && says AUTO_STATE=tagged'
teardown

echo "the search leaves alone a router that tags, a person's PVID, a trial and a routing stick"
follow_setup
run apply
echo "500 1022" >"$ONU_ROOT/run/omcid/gem-vlans"
echo "500 00:00:5e:00:53:01 learned" >"$T/fdb"
follow 6
check '[ "$(state)" = 4094 ] && says AUTO_STATE=tagged'
# The router stops: its address ages out.
: >"$T/fdb"
follow_from 0 6
check '[ "$(state)" = 500 ]'
run try 35
follow_from 0 6
check '[ "$(state)" = 35 ] && says AUTO_STATE=paused'
run keep
check 'says AUTO=off'
follow_from 0 6
check '[ "$(state)" = 35 ]'
run auto x
check '[ $rc -eq 2 ]'
run choose 5000
check '[ $rc -eq 2 ]'
# Passthrough, a person's choice: the management VLAN's PVID stays, though
# the operator's VLAN is still told.
run choose 4094
follow_from 0 6
check '[ "$(state)" = 4094 ] && says AUTO=off && says FOUND=500'
# From automatic to a person's with the VLAN in force: it is stored at once.
run auto on
follow_from 0 6
check '[ "$(state)" = 500 ]'
run choose 500
check 'grep -qx SFP_PVID=500 "$T/stored" && grep -qx SFP_PVID_AUTO=off "$T/stored"'
# A person sees every VLAN, with what it is for.
cp "$ONU_ROOT/run/omcid/gem-vlans" "$T/gem-vlans.was"
printf '100 1\n660 2\n700 3 tv\n' >"$ONU_ROOT/run/omcid/gem-vlans"
echo '660 660' >"$ONU_ROOT/run/omcid/voice-vlans"
run status
check 'echo "$out" | grep -qx "FOUND=100 660:voice 700:tv"'
rm "$ONU_ROOT/run/omcid/voice-vlans"
mv "$T/gem-vlans.was" "$ONU_ROOT/run/omcid/gem-vlans"
follow_from 0 6
check '[ "$(state)" = 500 ] && says AUTO=off'
run try 35
run keep
run auto on
check '[ $rc -eq 0 ]'
echo router >"$ONU_ROOT/run/omcid.mode"
follow_from 0 6
check '[ "$(state)" = 35 ]'
echo bridge >"$ONU_ROOT/run/omcid.mode"
follow_from 0 6
check '[ "$(state)" = 500 ]'
teardown

# While the stick routes to an untagged network of its own, the untagged frames
# stay that network's: a PVID chosen meanwhile is stored, and in force after.
follow_setup
run choose 500
: >"$ONU_ROOT/run/onu-pvid-hgu"
run runtime 1
check '[ "$(state)" = 1 ] && says PVID=500'
: >"$T/nl"
run choose 35
check '[ $rc -eq 0 ] && [ "$(state)" = 1 ] && says PVID=35'
check 'grep -q "eth0 pref 3 untagged hw trap" "$T/nl" && ! grep -q push "$T/nl"'
# Its connection's VLAN, which the switch forwards the flows in: both rules, no
# trap, and both go with the network.
echo 744 >"$ONU_ROOT/run/onu-pvid-hgu"
: >"$T/nl"
run runtime 1
check '[ $rc -eq 0 ] && [ "$(state)" = 1 ]'
check 'grep -q "filter add pon pref 3 vlan 744 hw pop" "$T/nl"'
check 'grep -q "filter add eth0 pref 3 untagged hw push 744" "$T/nl" && ! grep -q "hw trap" "$T/nl"'
check 'grep -q "filter del pon pref 3" "$T/nl"'
echo 1 >"$ONU_ROOT/run/onu-pvid-hgu"
: >"$T/nl"
run runtime 1
check 'grep -q "eth0 pref 3 untagged hw trap" "$T/nl" && ! grep -q "add pon" "$T/nl"'
run auto on
run auto off
check 'grep -qx SFP_PVID=35 "$ONU_ROOT/run/onu-system"'
rm "$ONU_ROOT/run/onu-pvid-hgu"
run apply
check '[ "$(state)" = 4094 ] && says PVID=35'
teardown

echo "a start: the management address first, then the stored PVID as a change"
for stored in "744 on" "744 off" "1 off"; do
	follow_setup
	want=${stored% *}
	printf 'SFP_PVID=%s\nSFP_PVID_AUTO=%s\n' "$want" "${stored#* }" >"$ONU_ROOT/run/onu-system"
	run apply
	check ': "$stored"; [ "$(state)" = 4094 ] && says "PVID=$want"'
	# Nothing of the operator's yet: it waits, however the store has it.
	follow 8
	check ': "$stored"; [ "$(history)" = "4094 " ]'
	case $want in 1) echo "0 1000" ;; *) echo "$want 1022" ;; esac >"$ONU_ROOT/run/omcid/gem-vlans"
	: >"$T/nl"
	follow_from 0 6
	check ': "$stored"; [ "$(cat "$T/history")" = "$want" ]'
	check ': "$stored"; [ "$(state)" = "$want" ] && [ ! -e "$ONU_ROOT/run/onu-pvid-next" ]'
	check ': "$stored"; grep -qx "filter add eth0 pref 3 dst 198.51.100.2 hw trap" "$T/nl"'
	teardown
done
# A person's PVID that the OLT did not set up: in force once it set up others,
# and on a line where it says nothing, after a while.
follow_setup
printf 'SFP_PVID=35\nSFP_PVID_AUTO=off\n' >"$ONU_ROOT/run/onu-system"
run apply
echo "500 1022" >"$ONU_ROOT/run/omcid/gem-vlans"
follow 16
check '[ "$(state)" = 35 ]'
rm "$ONU_ROOT/run/omcid/gem-vlans"
run apply
follow_from 0 100
check '[ "$(state)" = 4094 ]'
follow_from 0 126
check '[ "$(state)" = 35 ]'
# While it waits the OLT is looked at every second: in force in the second its
# VLAN is there.
run apply
echo '[ $step = 7 ] && echo "35 1022" >"$ONU_ROOT/run/omcid/gem-vlans"' >"$T/world"
follow_from 0 9
check '[ "$(state)" = 35 ] && [ "$(cat "$T/history")" = "4094
35" ]'
: >"$T/world"
rm "$ONU_ROOT/run/omcid/gem-vlans"
# What a person chooses meanwhile is in force at once, and nothing waits.
run apply
run choose 600
check '[ "$(state)" = 600 ] && [ ! -e "$ONU_ROOT/run/onu-pvid-next" ]'
teardown

# A PVID of 1 that an earlier build kept is a person's.
setup
echo SFP_PVID=1 >"$ONU_ROOT/run/onu-system"
run status
check 'echo "$out" | grep -qx AUTO=off'
teardown

echo "test_onu_pvid: $checks checks, $failures failed"
[ "$failures" -eq 0 ]
