// A pretend UFiber Loco for testing the flasher: an SSH server that answers the app's commands with the ONU's own
// bank program, built to work on files (locoos/tests), and a boot loader that chooses the bank as the Loco's does.
// The folder holds run.bin, other.bin, nvram.bin, sec.bin, data.bin, state, bank, marks. Files that change what happens:
// other-device, cut-info, drop-write, no-start, never-kept, no-restart, env (SIM_ settings, a line each).
package main

import (
	"bytes"
	"crypto/ed25519"
	"crypto/rand"
	"flag"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"os"
	"os/exec"
	"strings"
	"sync"
	"time"

	"golang.org/x/crypto/ssh"
)

var root, sim string
var tool []byte
var mu sync.Mutex
var since = time.Now()
var down time.Time

func has(f string) bool { _, e := os.Stat(root + "/" + f); return e == nil }
func text(f string) string { b, _ := os.ReadFile(root + "/" + f); return strings.TrimSpace(string(b)) }
func put(f, s string)      { os.WriteFile(root+"/"+f, []byte(s), 0o644) }
func note(s string) {
	f, _ := os.OpenFile(root+"/log", os.O_CREATE|os.O_APPEND|os.O_WRONLY, 0o644)
	fmt.Fprintln(f, s)
	f.Close()
}

func run(in io.Reader, out, er io.Writer, a ...string) int {
	c := exec.Command(sim, a...)
	c.Env = append(os.Environ(), "SIM_DIR="+root)
	c.Env = append(c.Env, strings.Fields(text("env"))...)
	c.Stdin, c.Stdout, c.Stderr = in, out, er
	if e := c.Run(); e != nil {
		if x, ok := e.(*exec.ExitError); ok {
			return x.ExitCode()
		}
		return 126
	}
	return 0
}
func info() map[string]string {
	var b bytes.Buffer
	run(nil, &b, io.Discard, "info")
	m := map[string]string{}
	for _, l := range strings.Split(b.String(), "\n") {
		k, v, _ := strings.Cut(l, " ")
		m[k] = v
	}
	return m
}

// The boot loader: the newest bank, the older, or the newest once; with one bank that one.
func boot() {
	mu.Lock()
	defer mu.Unlock()
	m := info()
	newest := m["OTHER"] == "-1" || atoi(m["RUNNING"]) > atoi(m["OTHER"])
	st, stay := m["STATE"], true
	if m["OTHER"] != "-1" {
		stay = (st != "1") == newest
	}
	if st == "2" {
		put("state", "1")
	}
	if !stay {
		os.Rename(root+"/run.bin", root+"/t")
		os.Rename(root+"/other.bin", root+"/run.bin")
		os.Rename(root+"/t", root+"/other.bin")
		put("bank", map[string]string{"0": "1", "1": "0"}[text("bank")])
	}
	since, down = time.Now().Add(1500*time.Millisecond), time.Now().Add(1500*time.Millisecond)
	note("boot " + info()["RUNNING"])
}
func atoi(s string) int { n := 0; fmt.Sscan(s, &n); return n }

func health(w http.ResponseWriter, q *http.Request) {
	mu.Lock()
	defer mu.Unlock()
	m := info()
	if q.URL.Path != "/api/health" || time.Now().Before(down) || m["RUNNING_LOCOOS"] == "" || has("no-start") {
		http.Error(w, "Ubiquiti", 404)
		return
	}
	state := "committed"
	if m["STATE"] == "1" && atoi(m["RUNNING"]) > atoi(m["OTHER"]) {
		state = "trial"
		if time.Since(since) > 3*time.Second {
			if has("never-kept") {
				state = "failed"
			} else {
				put("state", "0")
				state = "committed"
			}
		}
	}
	fmt.Fprintf(w, `{"ok":true,"trial":"%s"}`, state)
}

func command(s string, ch ssh.Channel) int {
	f := strings.Fields(s)
	switch {
	case strings.HasPrefix(s, "if [ -e /etc/UBNTUF_LOCO ]"):
		io.WriteString(ch, map[bool]string{false: "ONU loco\nDONE\n", true: "ONU other\nDONE\n"}[has("other-device")])
		return 0
	case strings.HasPrefix(s, "[ -e /etc/UBNTUF_LOCO ]"):
		got, _ := io.ReadAll(ch)
		if has("other-device") {
			io.WriteString(ch, "DEVICE other\nDONE\n")
			return 0
		}
		if !bytes.Equal(got, tool) {
			io.WriteString(ch.Stderr(), "the program did not arrive\n")
			return 0
		}
		var b bytes.Buffer
		run(nil, &b, ch.Stderr(), "info")
		o := b.Bytes()
		if has("cut-info") {
			o = o[:len(o)/2]
		}
		ch.Write(o)
		return 0
	case strings.HasPrefix(s, "( sleep 2; "):
		note("restart")
		if has("no-restart") {
			return 0
		}
		io.WriteString(ch, "OK\n")
		go func() { time.Sleep(700 * time.Millisecond); boot() }()
		return 0
	case len(f) > 1 && f[0] == "/var/onu-flasher/loco-boot":
		note(strings.Join(f[1:], " "))
		if f[1] == "write" && has("drop-write") {
			io.CopyN(io.Discard, ch, 3000000)
			return -1
		}
		mu.Lock()
		defer mu.Unlock()
		return run(ch, ch, ch.Stderr(), f[1:]...)
	}
	note("UNKNOWN " + s)
	return 127
}

func main() {
	flag.StringVar(&root, "root", "", "")
	flag.StringVar(&sim, "sim", "", "")
	tf := flag.String("tool", "", "")
	port := flag.String("port", "", "")
	web := flag.String("web", "", "")
	flag.Parse()
	tool, _ = os.ReadFile(*tf)
	_, key, _ := ed25519.GenerateKey(rand.Reader)
	signer, _ := ssh.NewSignerFromKey(key)
	cfg := &ssh.ServerConfig{PasswordCallback: func(c ssh.ConnMetadata, p []byte) (*ssh.Permissions, error) {
		if has("stock-login") && c.User() == "ubnt" && string(p) == "ubnt" || !has("stock-login") && c.User() == "ubnt" && string(p) == "ub nt\"1" {
			return nil, nil
		}
		return nil, fmt.Errorf("no")
	}}
	cfg.AddHostKey(signer)
	go http.ListenAndServe("127.0.0.1:"+*web, http.HandlerFunc(health))
	l, e := net.Listen("tcp", "127.0.0.1:"+*port)
	if e != nil {
		log.Fatal(e)
	}
	for {
		c, e := l.Accept()
		if e != nil {
			return
		}
		go func() {
			conn, chans, reqs, e := ssh.NewServerConn(c, cfg)
			if e != nil {
				return
			}
			go ssh.DiscardRequests(reqs)
			for n := range chans {
				ch, rq, _ := n.Accept()
				go func() {
					for r := range rq {
						if r.Type != "exec" {
							r.Reply(false, nil)
							continue
						}
						r.Reply(true, nil)
						code := command(string(r.Payload[4:]), ch)
						if code < 0 {
							conn.Close()
							return
						}
						ch.SendRequest("exit-status", false, ssh.Marshal(struct{ C uint32 }{uint32(code)}))
						ch.Close()
					}
				}()
			}
		}()
	}
}
