// A pretend Wave Fiber ONU for testing the flasher: an SSH server that runs the app's scripts in a shell
// whose /proc, /dev/mtd*, /tmp and tools point into a folder. Flash behaves like NOR: only erased blocks take data.
// go run . -root <folder> -port 2222 -web 8080
package main

import (
	"bytes"
	"crypto/ed25519"
	"crypto/rand"
	"crypto/sha256"
	"encoding/binary"
	"flag"
	"fmt"
	"hash/crc32"
	"io"
	"log"
	"net"
	"net/http"
	"os"
	"os/exec"
	"strings"
	"time"

	"golang.org/x/crypto/ssh"
)

const prelude = `
command() { echo "sh: command: not found" >&2; return 127; }
for t in tr sync mktemp rmdir sha256sum id which wc; do eval "$t() { echo $t: not found >&2; return 127; }"; done
head() { case "$1" in -c*) return 1;; esac; /usr/bin/head "$@"; }
nv() {
  if [ "$1" = getenv ]; then /usr/bin/grep "^$2=" $FAKEROOT/env || :; return 0; fi
  /usr/bin/grep -v "^$2=" $FAKEROOT/env > $FAKEROOT/env.new; echo "$2=$3" >> $FAKEROOT/env.new; /usr/bin/mv $FAKEROOT/env.new $FAKEROOT/env; echo "nv $2=$3" >> $FAKEROOT/log
}
flash_erase() { # -q dev 0 blocks
  echo "erase ${2##*/} $4" >> $FAKEROOT/log
  [ -e $FAKEROOT/fail-erase ] && return 1
  /usr/bin/head -c $(( $4 * 4096 )) /dev/zero | /usr/bin/tr '\000' '\377' | /usr/bin/dd of=$2 conv=notrunc bs=65536 2>/dev/null
}
cp() {
  echo "write ${2##*/}" >> $FAKEROOT/log
  n=$(/usr/bin/stat -c %s $1)
  [ $(/usr/bin/head -c $n $2 | /usr/bin/tr -d '\377' | /usr/bin/wc -c) = 0 ] || { echo "NOT ERASED" >> $FAKEROOT/log; return 1; }
  /usr/bin/dd if=$1 of=$2 conv=notrunc bs=65536 2>/dev/null
  if [ -e $FAKEROOT/fail-write ]; then printf X | /usr/bin/dd of=$2 conv=notrunc bs=1 seek=5000 2>/dev/null; fi
}
reboot() {
  echo reboot >> $FAKEROOT/log; : > $FAKEROOT/rebooted
  # WaveOS: the boot loader's choice; the Ubiquiti tests look at the settings as they were left
  if [ -e $FAKEROOT/etc/onu-update.keys ] && [ ! -e $FAKEROOT/no-start ]; then
    t=$(ev sw_tryactive); [ "$t" = 2 ] && t=$(ev sw_commit)
    echo "root=31:$((5+2*t))" > $FAKEROOT/proc/cmdline; es sw_tryactive 2
  fi
}
ev() { /usr/bin/sed -n "s/^$1=//p" $FAKEROOT/env; }
es() { /usr/bin/grep -v "^$1=" $FAKEROOT/env > $FAKEROOT/env.new; [ -z "$2" ] || echo "$1=$2" >> $FAKEROOT/env.new; /usr/bin/mv $FAKEROOT/env.new $FAKEROOT/env; }
sleep() { /usr/bin/sleep 0.1; }
pon() { if [ -e $FAKEROOT/no-fiber ]; then echo 'pon  GPON  O2 standby  ONU-ID -'; else echo 'pon  GPON  O5 operation for 9 s  ONU-ID 12'; fi; }
onu-update() {
  if [ "$1" = env ]; then
    shift
    for p in "$@"; do case "$p" in
      *=*) [ -e $FAKEROOT/fail-env ] && { echo "env2: write: I/O error" >&2; return 1; }; es "${p%%=*}" "${p#*=}"; echo "env $p" >> $FAKEROOT/log ;;
      *) /usr/bin/grep "^$p=" $FAKEROOT/env ;;
    esac; done; return 0
  fi
  echo "onu-update $*" >> $FAKEROOT/log
  case "$1" in
  write)
    /usr/bin/cat > $FAKEROOT/up
    [ -e $FAKEROOT/fail-write ] && { echo "onu-update: bank $3 does not read back as written" >&2; return 1; }
    kn=$((0x$(/usr/bin/od -An -tx1 -j12 -N4 $FAKEROOT/up | /usr/bin/tr -d ' '))); rn=$((0x$(/usr/bin/od -An -tx1 -j16 -N4 $FAKEROOT/up | /usr/bin/tr -d ' ')))
    for i in $((4+2*$3)) $((5+2*$3)); do n=$(/usr/bin/stat -c %s $FAKEROOT/dev/mtd$i); /usr/bin/head -c $n /dev/zero | /usr/bin/tr '\000' '\377' > $FAKEROOT/dev/mtd$i; done
    /usr/bin/tail -c +257 $FAKEROOT/up | /usr/bin/head -c $kn | /usr/bin/dd of=$FAKEROOT/dev/mtd$((4+2*$3)) conv=notrunc bs=65536 2>/dev/null
    /usr/bin/tail -c +$((257+kn)) $FAKEROOT/up | /usr/bin/head -c $rn | /usr/bin/dd of=$FAKEROOT/dev/mtd$((5+2*$3)) conv=notrunc bs=65536 2>/dev/null
    es sw_valid$3 1; es sw_version$3 "$(/usr/bin/dd if=$FAKEROOT/up bs=1 skip=96 count=64 2>/dev/null | /usr/bin/tr -d '\000')"
    echo "BANK=$3"; echo "VERSION=x"; echo "SIGNATURE=valid" ;;
  status)
    run=0; case "$(/usr/bin/cat $FAKEROOT/proc/cmdline)" in *31:7*) run=1;; esac
    echo x >> $FAKEROOT/looks                                   # kept at the second look, unless it never is
    [ $(/usr/bin/wc -l < $FAKEROOT/looks) -ge 2 ] && [ ! -e $FAKEROOT/never-kept ] && es sw_commit $run
    echo RUNNING=$run; echo "COMMITTED=$(ev sw_commit)" ;;
  try) es sw_tryactive $2; es onu_trial $2; echo "NEXT=$2" ;;
  esac
}
`

func main() {
	root := flag.String("root", "", "")
	port := flag.String("port", "2222", "")
	web := flag.String("web", "8080", "")
	sh := flag.String("sh", `C:\Program Files\Git\usr\bin\bash.exe`, "")
	other := flag.String("other", "", "write this image for another board to -out, and quit")
	out := flag.String("out", "", "")
	flag.Parse()
	if *other != "" {
		b, _ := os.ReadFile(*other)
		copy(b[32:96], append([]byte("odi,dfp-34x-2c3"), make([]byte, 49)...))
		binary.BigEndian.PutUint32(b[252:], crc32.ChecksumIEEE(b[:252]))
		h := sha256.Sum256(b[:len(b)-32])
		copy(b[len(b)-32:], h[:])
		os.WriteFile(*out, b, 0o644)
		return
	}
	r := strings.ReplaceAll(*root, `\`, "/")
	_, key, _ := ed25519.GenerateKey(rand.Reader)
	signer, _ := ssh.NewSignerFromKey(key)
	cfg := &ssh.ServerConfig{PasswordCallback: func(c ssh.ConnMetadata, p []byte) (*ssh.Permissions, error) {
		only, err := os.ReadFile(r + "/only-user") // the one name this ONU signs in
		if string(p) == "ub nt\"1" && (err != nil || strings.TrimSpace(string(only)) == c.User()) {
			return nil, nil
		}
		return nil, fmt.Errorf("no")
	}}
	cfg.AddHostKey(signer)
	go http.ListenAndServe("127.0.0.1:"+*web, http.HandlerFunc(func(w http.ResponseWriter, q *http.Request) {
		st, e1 := os.Stat(r + "/rebooted")
		_, e2 := os.Stat(r + "/no-start")
		_, e3 := os.Stat(r + "/etc/onu-update.keys")
		if e3 == nil && e1 == nil && time.Since(st.ModTime()) < 1500*time.Millisecond { // going down and up again
			panic(http.ErrAbortHandler)
		}
		if (e3 == nil || e1 == nil && e2 != nil) && q.URL.Path == "/api/health" {
			if _, e := os.Stat(r + "/keeps-itself"); e == nil && e1 == nil { // WaveOS v0.4
				state := "trial"
				if _, e := os.Stat(r + "/never-kept"); e == nil && time.Since(st.ModTime()) > 5*time.Second {
					state = "failed"
				} else if e != nil && time.Since(st.ModTime()) > 5*time.Second {
					state = "committed"
				}
				fmt.Fprintf(w, `{"ok":true,"setup":false,"trial":"%s"}`, state)
				return
			}
			fmt.Fprint(w, `{"ok":true}`)
			return
		}
		http.Redirect(w, q, "/login", 302)
	}))
	l, err := net.Listen("tcp", "127.0.0.1:"+*port)
	if err != nil {
		log.Fatal(err)
	}
	fix := strings.NewReplacer("/proc/mtd", "$FAKEROOT/proc/mtd", "/proc/cmdline", "$FAKEROOT/proc/cmdline", "/proc/meminfo", "$FAKEROOT/proc/meminfo",
		"/proc/ubnthal", "$FAKEROOT/proc/ubnthal", "/dev/mtd", "$FAKEROOT/dev/mtd", "/tmp/", "$FAKEROOT/tmp/", "/etc/", "$FAKEROOT/etc/", "/var/config/", "$FAKEROOT/var/config/",
		"/run/", "$FAKEROOT/run/", "/lib/modules/", "$FAKEROOT/lib/modules/", "[ -e /usr/bin/", "[ -e $FAKEROOT/usr/bin/")
	for {
		c, err := l.Accept()
		if err != nil {
			continue
		}
		go func() {
			sc, chans, reqs, err := ssh.NewServerConn(c, cfg)
			if err != nil {
				return
			}
			go ssh.DiscardRequests(reqs)
			for nc := range chans {
				ch, rq, _ := nc.Accept()
				go func() {
					for q := range rq {
						if q.Type != "exec" {
							q.Reply(q.Type == "env", nil)
							continue
						}
						q.Reply(true, nil)
						text := string(q.Payload[4:])
						in, _ := io.ReadAll(ch)
						if text == "sh" {
							text, in = string(in), nil
						}
						if _, e := os.Stat(r + "/drop-in-write"); e == nil && strings.Contains(text, "put sw_valid") {
							sc.Close() // the link dies as the write starts
							return
						}
						if _, e := os.Stat(r + "/corrupt-transfer"); e == nil && len(in) > 9000 {
							in[9000] ^= 1
						}
						cmd := exec.Command(*sh, "--norc", "--noprofile", "-c", "FAKEROOT='"+r+"'\n"+prelude+fix.Replace(text))
						cmd.Env = append(os.Environ(), "PATH=/usr/bin", "MSYSTEM=")
						cmd.Stdin = bytes.NewReader(in)
						cmd.Stdout = ch
						cmd.Stderr = ch.Stderr()
						code := uint32(0)
						if e := cmd.Run(); e != nil {
							code = 1
						}
						ch.SendRequest("exit-status", false, ssh.Marshal(struct{ C uint32 }{code}))
						ch.Close()
					}
				}()
			}
		}()
	}
}
