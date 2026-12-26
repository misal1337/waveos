#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# Tests of onu-installer on a flash made of files, over HTTP. INSTALLER names
# how it is started, and GOOD a file to install instead of a made one.

set -u
HERE=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${BUILD:-$HERE/build}
INSTALLER=${INSTALLER:-$BUILD/onu-installer}
T=$(mktemp -d)
pid=
trap '[ -z "$pid" ] || kill "$pid" 2>/dev/null; rm -rf "$T"' EXIT

exec python3 - "$HERE/../br2-external/board/vsol_v2802rh" "$T" "$INSTALLER" "${GOOD:-}" <<'P'
import os, shlex, socket, struct, subprocess, sys, time
sys.path.insert(0, sys.argv[1])
sys.dont_write_bytecode = True
import mkflash
t, command, given = sys.argv[2], shlex.split(sys.argv[3]), sys.argv[4]
checks = failures = 0
def check(what, ok):
    global checks, failures
    checks += 1
    if not ok:
        failures += 1
        print("  FAIL: " + what)

def fs(n):
    b = bytearray((i * 13 + 1) & 0xff for i in range(n))
    b[:4] = b"hsqs"; b[40:48] = struct.pack("<Q", n)
    return bytes(b)
kernel = mkflash.kernel_image(bytes((i * 7) & 0xff for i in range(300000)), 0)
good = open(given, "rb").read() if given else mkflash.web_file(kernel, fs(400000), "v1.0-test")
body = bytearray(b"\x11" * 200000)
body[0:13] = b"J[,mV1.2.2-1\0"; body[0x40:0x52] = b"J[,mweblogounknow\0"
stock = mkflash.header(bytes(body), 5) + bytes(body)
try:
    mkflash.web_file(kernel, fs(600000), "installer", mkflash.TAKEN)
    check("an installer that the maker's page cannot take is not made", False)
except ValueError:
    check("", True)

os.makedirs(t + "/proc"); os.makedirs(t + "/dev")
open(t + "/proc/mtd", "w").write('dev:    size   erasesize  name\nmtd0: 001b0000 00001000 "k0"\n'
    'mtd1: 001e9000 00001000 "r0"\nmtd2: 00020000 00001000 "config"\nmtd3: 00020000 00001000 "osk"\n')
SIZES = (0x1b0000, 0x1e9000, 0x20000, 0x20000)
def fresh():
    for n, size in enumerate(SIZES):
        open("%s/dev/mtd%d" % (t, n), "wb").write(bytes([0x50 + n]) * size)
def part(n): return open("%s/dev/mtd%d" % (t, n), "rb").read()
def flash(): return part(0) + part(1)

s = socket.socket(); s.bind(("127.0.0.1", 0)); port = s.getsockname()[1]; s.close()
def start():
    p = subprocess.Popen(command + ["--serve", str(port), t], stderr=subprocess.DEVNULL)
    for _ in range(100):
        try:
            socket.create_connection(("127.0.0.1", port), 1).close(); return p
        except OSError: time.sleep(0.1)
    sys.exit("FAIL: the installer does not answer")
def ask(head, data=b"", cut=False):
    c = socket.create_connection(("127.0.0.1", port), 30)
    try: c.sendall(head.replace("\n", "\r\n").encode() + data)
    except OSError: pass
    if cut: c.shutdown(socket.SHUT_WR)
    out = b""
    try:
        while True:
            b = c.recv(65536)
            if not b: break
            out += b
    except OSError: pass
    c.close()
    return out
def post(data, extra="X-Install: 1\n", length=None, cut=False):
    return ask("POST /install HTTP/1.1\nHost: x\n%sContent-Length: %d\n\n"
               % (extra, len(data) if length is None else length), data, cut)

fresh(); was = flash(); p = start()
r = ask("GET / HTTP/1.1\nHost: x\n\n")
check("the page", r.startswith(b"HTTP/1.1 200") and b"WaveOS installer" in r and r.endswith(b"</html>"))
check("no other page", ask("GET /x HTTP/1.1\n\n").startswith(b"HTTP/1.1 404"))
bad = bytearray(good); bad[0x5000] ^= 1
other = bytearray(stock); other[0x84:0x88] = b"xxxx"
check("another site's request", post(good, "").startswith(b"HTTP/1.1 403"))
check("a damaged file", post(bytes(bad)).startswith(b"HTTP/1.1 400"))
check("another board's file", post(bytes(other)).startswith(b"HTTP/1.1 400"))
check("a file cut short", post(good[:-100]).startswith(b"HTTP/1.1 400"))
check("a connection cut short", post(good[:50000], length=len(good), cut=True).startswith(b"HTTP/1.1 400"))
check("a file too large", post(b"", length=mkflash.PAGE + 200000).startswith(b"HTTP/1.1 413"))
check("no file", post(b"").startswith(b"HTTP/1.1 413"))
ask("GET / HTTP/1.1\nX: " + "a" * 9000)
check("nothing was written so far", flash() == was and p.poll() is None)
r = post(good)
check("WaveOS is taken", r.startswith(b"HTTP/1.1 200"))
check("the installer is done", p.wait(120) == 0)
check("WaveOS is in the flash", flash()[:len(good) - 64] == good[64:])
check("the settings and the unit's data stay", part(2) == b"\x52" * 0x20000 and part(3) == b"\x53" * 0x20000)
p = start()
r = post(stock, "X-Install: 1\nExpect: 100-continue\n")
check("the maker's firmware is taken", b"HTTP/1.1 200" in r and r.endswith(b"V1.2.2-1"))
check("the installer is done again", p.wait(120) == 0)
check("the maker's firmware is in the flash with its header", flash()[:len(stock)] == stock)
# A flash that cannot be opened: the page goes on.
os.rename(t + "/dev/mtd1", t + "/dev/away"); p = start()
post(good); time.sleep(0.5)
check("without a flash the page goes on", ask("GET / HTTP/1.1\n\n").startswith(b"HTTP/1.1 200"))
p.kill(); p.wait()
print("test_installer: %d checks, %d failed" % (checks, failures))
sys.exit(1 if failures else 0)
P
