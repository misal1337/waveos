"""The flasher against pretend Locos (fakeloco.go).
run.py APP.exe FAKELOCO.exe SIM.exe LOCO-BOOT FLASH-BACKUP-FOLDER UBIQUITI.img LOCOOS.img WAVEOS.bin [CASE...]"""
import os, sys, subprocess, shutil, time, zlib, tempfile, glob, struct
from concurrent.futures import ThreadPoolExecutor
app, fake, sim, tool, back, stock, loco, wave = map(os.path.abspath, sys.argv[1:9]); only = sys.argv[9:]
W = os.path.join(os.path.dirname(fake), 'run'); shutil.rmtree(W, ignore_errors=True); os.makedirs(W)
rd = lambda p: open(p, 'rb').read()
RUN, OTHER = rd(back + '/mtd4-image.bin'), rd(back + '/mtd5-image_update.bin'); B = 0x20000
PARTS = {'nvram': 'mtd3-nvram.bin', 'sec': 'mtd9-sec.bin', 'data': 'mtd2-data.bin'}
S, L = rd(stock), rd(loco); crc = lambda b: zlib.crc32(b) ^ 0xffffffff
def sealed(x): return bytes(x[:-20]) + struct.pack('>I', crc(bytes(x[:-20]))) + bytes(x[-16:])
x = bytearray(L); x[7000000] ^= 1; open(W + '/damaged.bin', 'wb').write(x)
x = bytearray(L); x[8:15] = b'UF_NANO'; open(W + '/other-device.bin', 'wb').write(sealed(x))
open(W + '/short.bin', 'wb').write(L[:-B]); open(W + '/not.bin', 'wb').write(b'hello' * 1000)
def flashed(img, n):
    """The bank as the writer leaves it, from the image and its new number."""
    b = bytearray(img[0x40 + 8 * B:-20]); b[0x2f:0x32] = b'%03d' % n; b[0x24:0x28] = struct.pack('>I', zlib.crc32(b[0x28:0x32], 0xffffffff) ^ 0xffffffff)
    return (bytes(b[:B]) + b'\xff' * (8 * B) + bytes(b[B:])).ljust(len(RUN), b'\xff')
def renum(bank, n):
    x = bytearray(bank); i = bytes(x[:8 * B]).find(b'cferam.'); x[i + 7:i + 10] = b'%03d' % n; x[i - 4:i] = struct.pack('>I', zlib.crc32(bytes(x[i:i + 10]), 0xffffffff) ^ 0xffffffff); return bytes(x)
NEW, NEWS = flashed(L, 5), flashed(S, 5); port = [24000]
def case(name, op, want, say, files=(), img=loco, bank=1, run=RUN, other=OTHER, state='0', num='0', marks='', env='', args=(), check=None, pw='ub nt"1', same=True, spi='sec'):
    d = os.path.join(W, name); os.makedirs(d + '/bk'); os.makedirs(d + '/local'); port[0] += 2; p = port[0]
    for k, v in PARTS.items(): shutil.copy(back + '/' + v, d + '/' + k + '.bin')
    if spi != 'sec': os.remove(d + '/sec.bin')
    if spi == 'spi_flash': open(d + '/spi_flash.bin', 'wb').write(SPI)
    put = lambda f, t: open(d + '/' + f, 'wb').write(t if isinstance(t, bytes) else t.encode())
    put('run.bin', run); put('other.bin', other); put('state', state); put('bank', num); put('marks', marks); put('env', env); put('log', '')
    for f in files: put(f, '')
    def go():
        f = subprocess.Popen([fake, '-root', d.replace('\\', '/'), '-sim', sim, '-tool', tool, '-port', str(p), '-web', str(p + 1)], stderr=open(d + '/fake.err', 'w'))
        try:
            time.sleep(1)
            e = dict(os.environ, LOCALAPPDATA=d + '\\local', ONUFLASH_BACKUPS=d + '\\bk', ONUFLASH_WAIT='14', ONUFLASH_PW=pw)
            subprocess.run([app, '--run=' + op, '--host=127.0.0.1', '--port=%d' % p, '--web=%d' % (p + 1), '--user=ubnt', '--bank=%d' % bank, '--file=' + img, '--out=' + d + '\\out.txt', *args], env=e, timeout=150)
            time.sleep(2.5 if op in ('start', 'flash') else 0)
        finally: f.terminate(); f.wait()
        out = open(d + '/out.txt', encoding='utf-8-sig').read(); log = open(d + '/log').read().split('\n')[:-1]; bad = []
        G = dict(run=rd(d + '/run.bin'), other=rd(d + '/other.bin'), state=rd(d + '/state').decode(), log=log, bk=glob.glob(d + '/bk/**/*.*', recursive=True), out=out)
        if ('\nOK\n' if want else '\nFAILED\n') not in '\n' + out: bad.append('result')
        if say not in out: bad.append('text')
        if any(rd(d + '/' + k + '.bin') != rd(back + '/' + v) for k, v in PARTS.items() if k != 'sec' or spi == 'sec'): bad.append('another partition was changed')
        if same and (G['run'] != run or G['other'] != other or G['state'] != state): bad.append('the ONU was changed')
        if any(l.startswith('UNKNOWN') for l in log): bad.append('unknown command')
        if check and not check(G): bad.append('check')
        print('ok  ' if not bad else 'FAIL', name, '' if not bad else '%s\n%s\n%s' % (bad, out[-700:], log)); sys.stdout.flush()
        shutil.rmtree(d, ignore_errors=True) if not bad else None
        return not bad
    return name, go
SPI = (rd(back + '/mtd9-sec.bin') + rd(back + '/mtd10-oops.bin') + rd(back + '/mtd11-rr.bin')).ljust(0x100000, b'\xff')
K = dict(run=RUN, other=OTHER); nb = ('--no-backup',)
def kept(g): return g['run'] == NEW and g['other'] == RUN and g['state'] == '0' and g['log'][-1] == 'boot 5'
def full(g):
    im = [p for p in g['bk'] if 'bank' in os.path.basename(p)]; fs = {os.path.basename(p): rd(p) for p in g['bk']}
    a = [p for p in im if 'Ubiquiti v4.10.3' in p]; u = rd(a[0]) if a else b''
    return len(im) == 2 and fs['image.bin'] == RUN and fs['image_update.bin'] == OTHER and fs['sec.bin'] == rd(back + '/mtd9-sec.bin') and fs['nvram.bin'] == rd(back + '/mtd3-nvram.bin') and original(u)
def original(u):
    """Made from the flash, it is Ubiquiti's file again: but for what the ONU itself keeps in the boot loader's blocks."""
    return len(u) == len(S) and u[0x40 + 8 * B:-20] == S[0x40 + 8 * B:-20] and u[-16:] == S[-16:] and u[0x40 + 0x580:0x40 + 0x980] == b'\xff' * 0x400
C = [
 case('check', 'check', True, 'Bank 1: Ubiquiti v3.1.4', check=lambda g: 'Bank 0: Ubiquiti v4.10.3.3768-cbe (running)' in g['out']),
 case('flash', 'flash', True, 'starts it from now on', check=lambda g: kept(g) and full(g), same=False),
 case('flash-from-3.x', 'flash', True, 'starts it from now on', spi='spi_flash', check=lambda g: kept(g) and len(g['bk']) == 8 and [rd(p) for p in g['bk'] if p.endswith('spi_flash.bin')] == [SPI], same=False),
 case('backup-part-missing', 'flash', False, 'no readable part called "sec"', spi='none', check=lambda g: not g['bk']),
 case('flash-no-backup', 'flash', True, 'starts it from now on', args=nb, check=lambda g: kept(g) and not g['bk'], same=False),
 case('flash-not-kept', 'flash', False, 'was not kept', files=['never-kept'], args=nb, check=lambda g: g['run'] == NEW and g['other'] == RUN and g['state'] == '1', same=False),
 case('flash-does-not-start', 'flash', False, 'goes back to the firmware it ran before by itself', files=['no-start'], args=nb, check=lambda g: g['other'] == RUN and g['state'] == '1', same=False),
 case('flash-ubiquiti', 'flash', True, 'still runs bank 0', img=stock, args=nb, check=lambda g: g['run'] == RUN and g['other'] == NEWS and g['state'] == '1' and not any('boot' in l for l in g['log']), same=False),
 case('flash-running-bank', 'flash', False, 'is running', bank=0),
 case('damaged', 'flash', False, 'checksum is wrong', img=W + '/damaged.bin'), case('other-device-image', 'flash', False, 'another device', img=W + '/other-device.bin'),
 case('short', 'flash', False, 'size is wrong', img=W + '/short.bin'), case('no-image', 'flash', False, "isn't a firmware image", img=W + '/not.bin'),
 case('wave-fiber-image', 'flash', False, 'This file is for the Wave Fiber, but this ONU is a UFiber Loco', img=wave, check=lambda g: not g['bk']),
 case('raw-part', 'flash', False, 'choose a file with "bank" in its name', img=back + '/mtd4-image.bin'),
 case('other-device', 'flash', False, "isn't a UFiber Loco or a Wave Fiber", files=['other-device']), case('cut-answer', 'flash', False, 'cut short', files=['cut-info']),
 case('wrong-password', 'check', False, 'refused the username or password', pw='nope'),
 case('ubiquiti-login', 'check', True, 'Bank 1: Ubiquiti v3.1.4', files=['stock-login'], pw='page password'),
 case('low-memory', 'flash', False, 'too little free memory', env='SIM_FULL=1', args=nb),
 case('line-lost', 'flash', False, 'was not touched', files=['drop-write'], args=nb),
 case('bad-write', 'flash', False, 'not written right', env='SIM_SPOIL=40', args=nb, check=lambda g: g['run'] == RUN and g['state'] == '0', same=False),
 case('no-restart', 'flash', False, 'Unplug its power', files=['no-restart'], args=nb, same=False),
 case('on-trial', 'flash', False, 'still on trial', run=NEW, other=RUN, state='1', marks='5 0.1\n', bank=0, num='1'),
 case('mid-change', 'flash', False, 'about to start its other bank', state='2'),
 # LocoOS 0.1 kept itself so that Ubiquiti's bank got the number 999.
 case('kept-by-0.1-start', 'start', True, 'restarting into Ubiquiti', run=NEW, other=renum(RUN, 999), marks='5 0.1\n', bank=1, num='0', check=lambda g: g['run'] == renum(RUN, 4) and g['other'] == NEW and g['state'] == '1', same=False),
 case('kept-by-0.1-flash', 'flash', True, 'runs from bank 1', run=NEW, other=renum(RUN, 999), marks='5 0.1\n', bank=1, num='0', args=nb, check=lambda g: g['run'] == flashed(L, 6) and g['other'] == NEW and g['state'] == '0', same=False),
 case('from-locoos', 'flash', True, 'runs from bank 0', run=NEW, other=RUN, marks='5 0.1\n', bank=0, num='1', args=nb, check=lambda g: g['run'] == flashed(L, 6) and g['other'] == NEW and g['state'] == '0', same=False),
 case('from-locoos-not-kept', 'flash', False, 'was not kept', files=['never-kept'], run=NEW, other=RUN, marks='5 0.1\n', bank=0, num='1', args=nb, check=lambda g: g['state'] == '1', same=False),
 case('start-older', 'start', True, 'restarting into Ubiquiti v4.10.3', run=NEW, other=RUN, marks='5 0.1\n', bank=0, num='1', check=lambda g: g['run'] == RUN and g['state'] == '1', same=False),
 case('start-locoos', 'start', True, 'starts it from now on', other=NEW, state='1', marks='5 0.1\n', check=lambda g: g['run'] == NEW and g['state'] == '0', same=False),
 case('start-ubiquiti-newest', 'start', True, 'restarting into Ubiquiti', other=NEWS, state='1', check=lambda g: g['run'] == NEWS and g['state'] == '0', same=False),
 case('start-damaged', 'start', False, 'damaged', other=OTHER[:29 * B] + b'\0' * (30 * B) + OTHER[59 * B:]),
 case('start-empty', 'start', False, 'holds no firmware', other=b'\xff' * len(OTHER)),
 case('save-running', 'save', True, 'Backed up and checked: Ubiquiti v4.10.3', bank=0, check=lambda g: len(g['bk']) == 1 and original(rd(g['bk'][0]))),
 case('save-locoos', 'save', True, 'Backed up and checked: LocoOS 0.', run=NEW, other=RUN, marks='5 0.1\n', bank=1, num='1', check=lambda g: len(g['bk']) == 1 and rd(g['bk'][0])[0x40 + 8 * B:-20] == L[0x40 + 8 * B:-20]),
]
with ThreadPoolExecutor(10) as ex: res = list(ex.map(lambda c: c[1](), [c for c in C if not only or c[0] in only]))
print('%d of %d' % (sum(res), len(res))); sys.exit(not all(res))
