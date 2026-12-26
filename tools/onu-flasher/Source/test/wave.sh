#!/bin/bash
# The flasher against pretend ONUs (fakeonu.go). run.sh <work folder> <full backup folder of a real ONU, Ubiquiti in both banks> <fakeonu.exe> <a WaveOS update-signed.bin> <a LocoOS .bin>
W=$1; B=$2; FAKE=$3; IMG=$4; LOCO=$5; APP="$(cd "$(dirname "$0")/../.." && pwd)/release/unsigned/ONU Flasher.exe"
rm -rf "$W/run"; mkdir -p "$W/run"; port=23000
cp "$IMG" "$W/bad.bin"; printf X | dd of="$W/bad.bin" bs=1 seek=100000 conv=notrunc 2>/dev/null
"$FAKE" -other "$(cygpath -m "$IMG")" -out "$(cygpath -m "$W/other.bin")"
names=(boot env env2 config k0 r0 k1 r1 hw sec oops rr data)
one() { # name op running-bank expected(OK|FAILED) expected-text setup-commands checks
  local n=$1 op=$2 bank=$3 want=$4 text=$5 setup=$6 checks=$7 p=$8 R="$W/run/$1" ro=$((3+2*0))
  mkdir -p "$R"/{proc/ubnthal,dev,tmp,etc,var/config,lib/modules,usr/bin,local,bk}
  for i in {0..12}; do cp "$B/mtd$i-${names[$i]}.bin" "$R/dev/mtd$i"; done
  cp "$B/proc-mtd.txt" "$R/proc/mtd"; echo "console=ttyS0 root=31:$((5+2*bank))" > "$R/proc/cmdline"
  echo "MemAvailable:      26556 kB" > "$R/proc/meminfo"; echo UBNT00000001 > "$R/proc/ubnthal/sn"; echo v4.11.1 > "$R/etc/version"
  echo x > "$R/var/config/rtl8290c_dev0.data"; touch "$R/lib/modules/europa_8290c_drv.ko" "$R/usr/bin/flash_erase" "$R/usr/bin/md5sum" "$R/log"
  tail -c +6 "$B/mtd1-env.bin" | tr '\0' '\n' | grep -a = | grep -av '^sw_[acvt]' > "$R/env"; printf 'sw_commit=%s\nsw_tryactive=2\nsw_valid0=1\nsw_valid1=1\n' $bank >> "$R/env"
  (cd "$R"; eval "$setup")
  "$FAKE" -root "$(cygpath -m "$R")" -port $p -web $((p+1000)) 2>"$R/fake.err" & local f=$!
  sleep 0.7
  LOCALAPPDATA="$(cygpath -w "$R/local")" ONUFLASH_BACKUPS="$(cygpath -w "$R/bk")" ONUFLASH_WAIT=10 ONUFLASH_PW="${PW-ub nt\"1}" \
    timeout 100 "$APP" --run=$op --host=127.0.0.1 --port=$p --web=$((p+1000)) --user=${USR-ubnt} $ARGS --bank=${BANK-$((1-bank))} --file="$(cygpath -w "${FILE-$IMG}")" --out="$(cygpath -w "$R/out.txt")"
  sleep 0.8                                                      # the restart comes a moment after the answer
  kill $f 2>/dev/null
  local bad=""
  grep -q "^$want" "$R/out.txt" || bad="$bad result"
  grep -q -- "$text" "$R/out.txt" || bad="$bad text"
  [ "$checks" = skip ] && checks=spare
  local spare="$((4+2*(1-bank))) $((5+2*(1-bank)))"
  [ "$checks" = reef ] || for i in {0..12}; do case " $spare " in *" $i "*) [ "$checks" = spare ] && continue;; esac
    cmp -s "$B/mtd$i-${names[$i]}.bin" "$R/dev/mtd$i" || bad="$bad mtd$i-changed"; done
  (cd "$R"; eval "$9") || bad="$bad check"
  if [ -z "$bad" ]; then echo "PASS $n"; else echo "FAIL $n:$bad"; tail -n 4 "$R/out.txt"; tail -n 12 "$R/log"; fi
}
KN=$((0x$(od -An -tx1 -j12 -N4 "$IMG" | tr -d ' '))); RN=$((0x$(od -An -tx1 -j16 -N4 "$IMG" | tr -d ' ')))
FV=$(dd if="$IMG" bs=1 skip=96 count=64 2>/dev/null | tr -d '\000')
holds() { # bank image: the image is there byte for byte
  cmp -n $KN -i 256:0 "$IMG" dev/mtd$((4+2*$1)) && cmp -n $RN -i $((256+KN)):0 "$IMG" dev/mtd$((5+2*$1)); }
flashed() { # bank: written, trial armed, commit untouched, restart last
  holds $1 && grep -qx "sw_version$1=$FV" env &&
  grep -qx "sw_tryactive=$1" env && grep -qx "sw_commit=$((1-$1))" env && grep -qx "sw_valid$1=1" env && grep -qx "onu_trial=$1" env &&
  [ "$(tail -n 1 log)" = reboot ] && [ "$(head -n 1 log)" = "nv sw_valid$1=0" ] && ! grep -q 'NOT ERASED' log && [ -z "$(ls tmp)" ] && backedup; }
backedup() { cmp bk/*/full-flash-16MiB.bin <(cat "$B/full-flash-16MiB.bin") || [ -e reefbank ]; }
untouched() { [ ! -s log ]; }
safe() { grep -qx "sw_tryactive=2" env && grep -qx "sw_commit=$1" env && [ ! -e rebooted ]; }
t() { while [ $(jobs -rp | wc -l) -ge 8 ]; do sleep 0.2; done; port=$((port+1)); one "$1" "$2" "$3" "$4" "$5" "$6" "$7" $port "$8" & }
# a WaveOS ONU: the image in the running bank 0, Ubiquiti in bank 1
reef='touch etc/onu-update.keys reefbank; rm -r proc/ubnthal; printf "%s\n" "sw_version0='$FV'" "sw_version1=v4.11.1.808-e79" >> env; for x in 0; do head -c 2097152 /dev/zero | tr "\000" "\377" > dev/mtd4; head -c 5439488 /dev/zero | tr "\000" "\377" > dev/mtd5; done; tail -c +257 "$IMG" | head -c $KN | dd of=dev/mtd4 conv=notrunc 2>/dev/null; tail -c +$((257+KN)) "$IMG" | head -c $RN | dd of=dev/mtd5 conv=notrunc 2>/dev/null; cp dev/mtd4 b4; cp dev/mtd5 b5'
bank0same() { cmp b4 dev/mtd4 && cmp b5 dev/mtd5; }
unit() { for i in 0 1 2 3 8 9 10 11 12; do cmp "$B/mtd$i-${names[$i]}.bin" dev/mtd$i || return 1; done; }
t flash-from-bank1 flash 1 OK "on trial" "" spare "flashed 0"
t flash-from-bank0 flash 0 OK "on trial" "" spare "flashed 1"
ARGS=--no-backup t flash-no-backup flash 1 OK "on trial" "touch reefbank" spare 'flashed 0 && [ -z "$(ls bk)" ]'
ARGS=--no-backup t flash-no-backup-fails flash 1 FAILED "read back right" "touch fail-write" spare 'safe 1 && [ -z "$(ls bk)" ]'
t flash-keeps-itself flash 1 OK "starts it from now on" "touch keeps-itself" spare "flashed 0"
t flash-keeps-itself-not flash 1 FAILED "it was not kept" "touch keeps-itself never-kept" spare "flashed 0"
t check check 1 OK "Ubiquiti v4" 'printf "sw_version0=v4.10.3\nsw_version1=v4.11.1\n" >> env' all untouched
BANK=1 t save-running save 1 OK "Backed up and checked: Ubiquiti" "" all 'untouched && [ "$(head -c 4 "$(find bk -name "*.bin")")" = ONUF ] && cmp -n 1890000 -i 256:0 "$(find bk -name "*.bin")" "$B/mtd6-k1.bin"'
t save-empty save 1 FAILED "holds no firmware" "head -c 2097152 /dev/zero > dev/mtd4; cp dev/mtd4 x4" skip untouched
BANK=1 t flash-running-bank flash 1 FAILED "is running" "" all untouched
FILE="$B/mtd4-k0.bin" t half-image flash 1 FAILED "one half" "" all untouched
FILE="$B/device-md5.txt" t not-an-image flash 1 FAILED "firmware image" "" all untouched
FILE="$LOCO" t loco-image flash 1 FAILED "This file is for the UFiber Loco, but this ONU is a Wave Fiber" "" all 'untouched && [ -z "$(ls bk)" ]'
FILE="$W/bad.bin" t damaged-image flash 1 FAILED "checksum is wrong" "" all untouched
FILE="$W/other.bin" t other-board flash 1 FAILED "another device" "" all untouched
t start-stock start 1 OK "restarting into Ubiquiti" "" all 'grep -qx sw_commit=0 env && grep -qx sw_tryactive=2 env && [ -e rebooted ]'
t start-reef-from-stock start 1 OK "on trial" "$reef; rm etc/onu-update.keys; mkdir -p proc/ubnthal; echo UBNT1 > proc/ubnthal/sn" skip 'grep -qx sw_commit=1 env && grep -qx sw_tryactive=0 env && grep -qx onu_trial=0 env && [ -e rebooted ]'
t start-damaged start 1 FAILED "damaged" "printf XXXX | dd of=dev/mtd4 bs=1 seek=90000 conv=notrunc 2>/dev/null" skip 'untouched && safe 1'
t start-incomplete start 1 FAILED "no whole firmware" "sed -i s/^sw_valid0=.*/sw_valid0=0/ env" all untouched
t wrong-layout flash 1 FAILED "flash layout" "sed -i 's/00530000/00520000/' proc/mtd" all untouched
t extra-partition flash 1 FAILED "flash layout" "echo 'mtd13: 00010000 00001000 \"x\"' >> proc/mtd" all untouched
t no-calibration flash 1 FAILED "laser calibration" "rm var/config/*" all untouched
t other-device flash 1 FAILED "isn't a UFiber Loco or a Wave Fiber" "rm -r proc/ubnthal" all untouched
t on-trial-already flash 1 FAILED "middle of a firmware change" "sed -i s/^sw_commit=.*/sw_commit=0/ env" all untouched
t unknown-bank flash 1 FAILED "which firmware bank" "echo root=/dev/ram > proc/cmdline" all untouched
t low-memory flash 1 FAILED "too little free memory" "echo 'MemAvailable: 9000 kB' > proc/meminfo" all untouched
t corrupt-transfer flash 1 FAILED "did not arrive intact" "touch corrupt-transfer" all "untouched && safe 1"
t erase-fails flash 1 FAILED "erasing the bank" "touch fail-erase" all "safe 1"
t bad-write flash 1 FAILED "read back right" "touch fail-write" spare "safe 1"
t link-lost flash 1 FAILED "was not touched" "touch drop-in-write" all "untouched && safe 1"
t does-not-start flash 1 FAILED "goes back to the firmware it ran before by itself" "touch no-start" spare "flashed 0"
export USR=root
t reef-check check 0 OK "(running)" "$reef" reef untouched
t reef-flash flash 0 OK "runs from bank 1" "$reef" reef 'holds 1 && bank0same && unit && grep -qx sw_commit=1 env'
t reef-flash-not-kept flash 0 FAILED "did not keep itself: the fiber" "$reef; touch never-kept no-fiber" reef 'holds 1 && bank0same && unit && grep -qx sw_commit=0 env'
t trial-keep check 0 OK "is kept" "$reef; sed -i s/^sw_commit=.*/sw_commit=1/ env" reef 'bank0same && unit && grep -qx sw_commit=0 env && [ ! -e rebooted ]'
t trial-not-kept check 0 FAILED "did not keep itself\\." "$reef; touch never-kept; sed -i s/^sw_commit=.*/sw_commit=1/ env" reef 'bank0same && grep -qx sw_commit=1 env'
ARGS=--keep t keep-password check 0 OK "is kept" "$reef; sed -i s/^sw_commit=.*/sw_commit=1/ env" reef 'bank0same && grep -qx sw_commit=0 env'
ARGS=--keep PW=wrong t keep-wrong-password check 0 FAILED "WaveOS refused that password" "$reef; sed -i s/^sw_commit=.*/sw_commit=1/ env" reef 'bank0same && grep -qx sw_commit=1 env'
ARGS=--keep t keep-went-back check 1 FAILED "went back to the firmware it ran before" "" all untouched
t reef-flash-fails flash 0 FAILED "Not flashed" "$reef; touch fail-write" reef 'bank0same && unit && [ ! -e rebooted ]'
t reef-on-trial flash 0 FAILED "still on trial" "$reef; sed -i s/^sw_commit=.*/sw_commit=1/ env" reef 'untouched && bank0same'
BANK=0 t reef-save save 0 OK "Backed up and checked: WaveOS" "$reef" reef 'untouched && find bk -name "*.bin" -exec cmp {} "$IMG" \;  && cmp "$(find bk -name "*.bin")" "$IMG"'
t reef-to-stock start 0 OK "restarting into Ubiquiti" "$reef" reef 'grep -qx sw_commit=1 env && grep -qx sw_tryactive=2 env && [ -e rebooted ]'
t reef-trial-to-stock start 0 OK "restarting into Ubiquiti" "$reef; sed -i s/^sw_commit=.*/sw_commit=1/ env" reef 'grep -qx sw_commit=1 env && [ -e rebooted ]'
t reef-to-stock-refused start 0 FAILED "Not switched" "$reef; touch fail-env" reef '[ ! -e rebooted ]'
USR=admin t admin-on-original check 0 OK "(running)" "$reef; echo root > only-user" reef untouched
USR=root t root-on-ours check 0 OK "(running)" "$reef; echo admin > only-user" reef untouched
USR=root ARGS=--keep t keep-other-name check 0 OK "is kept" "$reef; echo admin > only-user; sed -i s/^sw_commit=.*/sw_commit=1/ env" reef 'bank0same && grep -qx sw_commit=0 env'
export USR=ubnt
PW=wrong t wrong-password flash 1 FAILED "refused the username or password" "" all untouched
wait
