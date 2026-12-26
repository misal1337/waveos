// The Ubiquiti Wave Fiber: what is read and written on it, and how.
// What may be written on the ONU, and nothing else:
//   - the kernel and rootfs of the bank that is NOT running (k0/r0 or k1/r1)
//   - U-Boot variables that choose the bank, through the running firmware's own tool (nv, onu-update)
// boot, hw (laser calibration), sec (identity), config and the running bank are only ever read.
// WaveOS is started once, on trial (sw_tryactive); sw_commit keeps naming the running bank, so any failure ends
// in the firmware that runs now. WaveOS commits itself once the PON is up and someone signed in: the web
// page does not count before WaveOS v0.3, an SSH login does, so the app logs in and waits for it (waitKept). The Ubiquiti
// firmware cannot do that, so it is only started when asked to, and then for good (sw_commit).
//
// The stock shell has no "command", tr, sync, mktemp, head -c...: the scripts use only what is there.
// Every script is one { } block, so a connection cut half way runs nothing.

#define WAVE_BLK 4096
#define WAVE_FLASH_SIZE (16 * 1024 * 1024)

typedef struct { const char* name; unsigned size, off; BOOL moving; } WAVE_Part;
// the Wave Fiber's flash; moving: may change while the ONU runs, so it is read again when it did
static const WAVE_Part WAVE_PARTS[] = {
    { "boot",   0x040000, 0x000000 }, { "env",  0x002000, 0x040000, TRUE }, { "env2", 0x002000, 0x042000, TRUE },
    { "config", 0x03c000, 0x044000, TRUE }, { "k0", 0x200000, 0x080000 }, { "r0", 0x530000, 0x280000 },
    { "k1",     0x200000, 0x830000 }, { "r1",  0x530000, 0xa30000 }, { "hw", 0x010000, 0xfe0000 },
    { "sec",    0x010000, 0xff0000 }, { "oops", 0x070000, 0x7b0000, TRUE }, { "rr", 0x010000, 0x820000, TRUE },
    { "data",   0x080000, 0xf60000, TRUE },
};
_Static_assert(sizeof WAVE_PARTS / sizeof WAVE_PARTS[0] == WAVE_NPARTS, "the parts");

// ---------- images: an update file (onu-utils/src/update.h of ReefOS) ----------
//   256-byte header "ONUF", big-endian (kernel and rootfs lengths, time, board, version, CRC32), the kernel (uImage),
//   the rootfs (SquashFS, in a release with its signature behind it), and the SHA-256 of all that.
// A bank saved from an ONU, the Ubiquiti firmware too, gets the same form, as WaveOS's own "onu-update read" gives it.
#define WAVE_BOARD "ubnt,wave-fiber-onu"
#define WAVE_HDR 256
#define WAVE_K_MAX 0x200000u
#define WAVE_R_MAX 0x530000u

static unsigned long long waveSquashUsed(const BYTE* r) { unsigned long long v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | r[40 + i]; return v; }


// what a bank or an image is, by its first bytes: the kernel's 64, the rootfs's 4
static int waveKindOf(const BYTE* k, const BYTE* r) {
    if (rd32(k) != 0x27051956u || memcmp(r, "hsqs", 4)) return K_EMPTY;
    return memcmp(k + 32, "Linux-", 6) ? K_STOCK : K_REEF;       // WaveOS names its version, Ubiquiti's says "Linux Kernel Image"
}

// NULL when im->p is a whole image for this ONU; else what is wrong with it
static const wchar_t* waveImgCheck(Image* im) {
    const BYTE* p = im->p;
    im->dev = D_WAVE;
    if (im->n >= 4 && (rd32(p) == 0x27051956u || !memcmp(p, "hsqs", 4)))
        return L"This is only one half of a firmware. Choose the file that ends in update-signed.bin.";
    if (im->n < WAVE_HDR + 64 + 96 + 32 || memcmp(p, "ONUF", 4)) return L"This isn't a firmware image for the ONU. For WaveOS, choose the .bin file from its download.";
    if (rd32(p + 4) != 1 || rd32(p + 8) != WAVE_HDR) return L"This image has a newer format, which this app doesn't know.";
    if (crcOf(p, 252) != rd32(p + 252) || p[95] || p[159]) return L"This image is damaged. Download it again.";
    if (strcmp((const char*)p + 32, WAVE_BOARD)) return L"This image is for another device, not the Wave Fiber ONU.";
    im->kn = rd32(p + 12); im->rn = rd32(p + 16);
    if (im->kn < 64 || im->rn < 96 || im->kn > WAVE_K_MAX || im->rn > WAVE_R_MAX || (size_t)WAVE_HDR + im->kn + im->rn + 32 != im->n) return L"This image is damaged: its size is wrong. Download it again.";
    char hex[65], end[65];
    if (!hashHex(BCRYPT_SHA256_ALGORITHM, p, im->n - 32, hex)) return L"Windows couldn't check the image.";
    for (int i = 0; i < 32; i++) sprintf(end + 2 * i, "%02x", p[im->n - 32 + i]);
    if (strcmp(hex, end)) return L"This image is damaged: its checksum is wrong. Download it again.";
    const BYTE *k = p + WAVE_HDR, *r = k + im->kn;
    BYTE h[64];
    memcpy(h, k, 64); memset(h + 4, 0, 4);
    if (rd32(k) != 0x27051956u || crcOf(h, 64) != rd32(k + 4) || rd32(k + 12) + 64 != im->kn || crcOf(k + 64, im->kn - 64) != rd32(k + 24)) return L"The kernel in this image is damaged.";
    if (memcmp(r, "hsqs", 4) || waveSquashUsed(r) < 96 || waveSquashUsed(r) > im->rn) return L"The system in this image is damaged.";
    im->kind = waveKindOf(k, r);
    int n = 0;
    for (const char* c = (const char*)p + 96; *c && n < 60; c++)     // goes into a script: plain characters only
        if ((*c >= '0' && *c <= '9') || (*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || strchr("._+-", *c)) im->ver[n++] = *c;
    im->ver[n] = 0;
    if (!n) strcpy(im->ver, "unknown");
    return NULL;
}
// from a bank's two partitions, whole
static const wchar_t* waveImgFromBank(const BYTE* k, const BYTE* r, const char* ver, Image* im) {
    memset(im, 0, sizeof *im);
    if (waveKindOf(k, r) == K_EMPTY) return L"This bank holds no firmware.";
    unsigned long long kn = (unsigned long long)rd32(k + 12) + 64, rn = waveSquashUsed(r);
    if (kn > WAVE_K_MAX || rn < 96 || rn > WAVE_R_MAX) return L"The firmware in this bank is damaged.";
    if (rn + 128 <= WAVE_R_MAX && !memcmp(r + rn, "ONUS", 4)) rn += 128;     // a release's signature
    im->n = WAVE_HDR + (size_t)kn + (size_t)rn + 32;
    if (!(im->p = (BYTE*)calloc(1, im->n))) return L"Out of memory.";
    BYTE* p = im->p;
    memcpy(p, "ONUF", 4); wr32(p + 4, 1); wr32(p + 8, WAVE_HDR); wr32(p + 12, (unsigned)kn); wr32(p + 16, (unsigned)rn);
    memcpy(p + 28, k + 8, 4);
    strcpy((char*)p + 32, WAVE_BOARD);
    lstrcpynA((char*)p + 96, ver[0] ? ver : "unknown", 64);
    wr32(p + 252, crcOf(p, 252));
    memcpy(p + WAVE_HDR, k, (size_t)kn);
    memcpy(p + WAVE_HDR + kn, r, (size_t)rn);
    char hex[65];
    if (!hashHex(BCRYPT_SHA256_ALGORITHM, p, im->n - 32, hex)) { imgFree(im); return L"Windows couldn't make the checksum."; }
    for (int i = 0; i < 32; i++) { unsigned v; sscanf(hex + 2 * i, "%2x", &v); p[im->n - 32 + i] = (BYTE)v; }
    const wchar_t* why = waveImgCheck(im);
    if (why) imgFree(im);
    return why ? L"The firmware in this bank is damaged." : NULL;
}

// ---------- check: is this a Wave Fiber ONU, which bank runs, and what is in both ----------
#define WAVE_SETPATH "PATH=/sbin:/usr/sbin:/bin:/usr/bin:$PATH\n"
static const char WAVE_SCRIPT_CHECK[] =
    "{\n" WAVE_SETPATH
    "K=other\n"
    "if [ -e /etc/onu-update.keys ]; then K=reefos; elif [ -e /proc/ubnthal/sn ]; then K=stock; fi\n"
    "echo \"KIND $K\"\n"
    "sed 's/^/MTD /' /proc/mtd\n"
    "echo \"CMDLINE $(cat /proc/cmdline)\"\n"
    "echo \"MEM $(sed -n 's/^MemAvailable: *\\([0-9]*\\) kB.*/\\1/p' /proc/meminfo)\"\n"
    "if [ $K = stock ]; then\n"
    "  get() { nv getenv $1 2>/dev/null </dev/null | sed -n \"s/^$1=//p\"; }\n"
    "  echo \"SN $(cat /proc/ubnthal/sn)\"\n"
    "  if [ -s /var/config/rtl8290c_dev0.data ] && [ -e /lib/modules/europa_8290c_drv.ko ]; then echo 'CAL yes'; else echo 'CAL no'; fi\n"
    "  if [ -e /usr/bin/flash_erase ] && [ -e /usr/bin/md5sum ]; then echo 'TOOLS yes'; else echo 'TOOLS no'; fi\n"
    "elif [ $K = reefos ]; then\n"
    "  get() { onu-update env $1 2>/dev/null </dev/null | sed -n \"s/^$1=//p\"; }\n"
    "else exit 0; fi\n"
    "for v in sw_commit sw_tryactive bootcmd sw_version0 sw_version1 sw_valid0 sw_valid1; do echo \"ENV_$v $(get $v)\"; done\n"
    "echo DONE\n"
    "exit 0\n"
    "}\n";
// the first bytes of both banks: 64 of each kernel, 96 of each rootfs
static const char WAVE_SCRIPT_HEADS[] = "{\nfor n in 4 5 6 7; do dd if=/dev/mtd$n bs=96 count=1 2>/dev/null; done\nexit 0\n}\n";

static BOOL waveCheck(Job* j) {
    Res r;
    if (!script(j, WAVE_SCRIPT_CHECK, 40000, &r)) { resFree(&r); return FALSE; }
    char kind[32] = "", v[1024], key[24];
    BOOL ok = FALSE;
    outVal(r.out, "KIND", kind, sizeof kind);
    j->reef = !strcmp(kind, "reefos");
    if (strcmp(kind, "stock") && !j->reef) { fail(j, L"This isn't a UFiber Loco or a Wave Fiber. Nothing was changed."); goto end; }
    if (!outVal(r.out, "DONE", v, sizeof v)) { fail(j, L"The ONU's answer was cut short. Try again. Nothing was changed."); goto end; }
    // the flash map: every partition with its size, and none besides. The banks are mtd4 to mtd7 in both firmwares.
    int lines = 0;
    for (const char* p = r.out; (p = strstr(p, "MTD mtd")); p++) lines++;
    for (int i = 0; i < WAVE_NPARTS; i++) {
        j->mtd[i] = -1;
        for (int m = 0; m < WAVE_NPARTS; m++) {
            char want[80];
            sprintf(want, "MTD mtd%d: %08x 00001000 \"%s\"\n", m, WAVE_PARTS[i].size, WAVE_PARTS[i].name);
            if (strstr(r.out, want)) j->mtd[i] = m;
        }
        if (j->mtd[i] < 0 || (j->mtd[i] != i && (!j->reef || i < 8))) { fail(j, L"This ONU's flash layout is not the Wave Fiber's (%hs). Nothing was changed.", WAVE_PARTS[i].name); goto end; }
    }
    if (lines != WAVE_NPARTS) { fail(j, L"This ONU's flash layout is not the Wave Fiber's. Nothing was changed."); goto end; }
    if (!j->reef) {
        outVal(r.out, "CAL", v, sizeof v);
        if (strcmp(v, "yes")) { fail(j, L"This ONU has no RTL8290C laser calibration, so WaveOS could not run its laser. Nothing was changed."); goto end; }
        outVal(r.out, "TOOLS", v, sizeof v);
        if (strcmp(v, "yes")) { fail(j, L"This ONU's firmware lacks the tools for flashing. Update the Ubiquiti firmware first. Nothing was changed."); goto end; }
    }
    outVal(r.out, "CMDLINE", v, sizeof v - 2);
    strcat(v, " ");
    j->run = strstr(v, "root=31:5 ") ? 0 : strstr(v, "root=31:7 ") ? 1 : -1;
    if (j->run < 0) { fail(j, L"Couldn't tell which firmware bank is running. Nothing was changed."); goto end; }
    outVal(r.out, "ENV_bootcmd", v, sizeof v);
    if (!strstr(v, "boot_by_tryactive") || !strstr(v, "boot_by_commit")) { fail(j, L"This ONU's boot loader has no trial start. Nothing was changed."); goto end; }
    char want[4] = { (char)('0' + j->run), 0 };
    outVal(r.out, "ENV_sw_commit", v, sizeof v);
    j->settled = !strcmp(v, want);
    j->trial = j->reef && !j->settled;
    outVal(r.out, "ENV_sw_tryactive", v, sizeof v);
    if (strcmp(v, "2")) j->settled = FALSE;
    outVal(r.out, "MEM", v, sizeof v);
    j->memKB = atoi(v);
    outVal(r.out, "SN", j->sn, sizeof j->sn);
    for (int b = 0; b < 2; b++) {
        sprintf(key, "ENV_sw_version%d", b);
        outVal(r.out, key, v, sizeof v);
        const char* s = !strncmp(v, "reefos-", 7) ? v + 7 : v;
        lstrcpynA(j->bank[b].ver, s, sizeof j->bank[b].ver);
        sprintf(key, "ENV_sw_valid%d", b);
        outVal(r.out, key, v, sizeof v);
        j->bank[b].cut = b != j->run && !strcmp(v, "0");
    }
    resFree(&r);
    if (!script(j, WAVE_SCRIPT_HEADS, 30000, &r)) goto end;
    if (r.len != 4 * 96) { fail(j, L"Couldn't read the ONU's firmware banks. Nothing was changed."); goto end; }
    for (int b = 0; b < 2; b++) j->bank[b].kind = waveKindOf((BYTE*)r.out + b * 192, (BYTE*)r.out + b * 192 + 96);
    j->known = TRUE;
    ok = TRUE;
end:
    resFree(&r);
    return ok;
}

static BOOL waveIsSettled(Job* j) {
    if (j->settled) return TRUE;
    return fail(j, j->reef ? L"WaveOS is still on trial. Click Check and wait until it is kept. Then try again. Nothing was changed."
                           : L"The ONU is in the middle of a firmware change. Restart it, then try again. Nothing was changed.");
}

static BOOL waveReadPart(Job* j, int i, BYTE* to, char md5[33]) {
    const WAVE_Part* p = &WAVE_PARTS[i];
    Res r = { 0 };
    char s[200];
    sprintf(s, "{\ncat /dev/mtd%d\nmd5sum < /dev/mtd%d\nexit 0\n}\n", j->mtd[i], j->mtd[i]);     // the partition, then its sum
    for (int tries = 0; ; tries++) {
        if (!script(j, s, 90000, &r)) { resFree(&r); return FALSE; }
        char mine[33] = "";
        if (r.len >= p->size + 32) {
            hashHex(BCRYPT_MD5_ALGORITHM, r.out, p->size, mine);
            memcpy(md5, r.out + p->size, 32); md5[32] = 0;
        }
        BOOL same = mine[0] && !strcmp(mine, md5);
        if (same) memcpy(to, r.out, p->size);
        resFree(&r);
        if (same) return TRUE;
        if (tries >= (p->moving ? 4 : 1)) return fail(j, L"The copy of \"%hs\" did not match the ONU's checksum. Nothing was changed on the ONU.", p->name);
    }
}

// the whole flash, and each bank's firmware as an image that can be flashed again
static BOOL waveBackup(Job* j) {
    BYTE* img = (BYTE*)malloc(WAVE_FLASH_SIZE);
    char md5[WAVE_NPARTS][33];
    BOOL ok = FALSE;
    if (!img) return fail(j, L"Out of memory.");
    wchar_t dir[MAX_PATH], path[MAX_PATH + 64], t[40];
    if (!backupDir(j, dir)) goto end;
    for (int i = 0; i < WAVE_NPARTS; i++) {
        wchar_t t[120];
        swprintf(t, 120, L"Backing up the ONU: %hs (%d of %d)…", WAVE_PARTS[i].name, i + 1, WAVE_NPARTS);
        say(j, 5 + 45 * i / WAVE_NPARTS, t);
        if (!waveReadPart(j, i, img + WAVE_PARTS[i].off, md5[i])) goto end;
    }
    char sn[32];
    int n = 0;
    for (const char* c = j->sn; *c && n < 24; c++) if ((*c >= '0' && *c <= '9') || (*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z')) sn[n++] = *c;
    sn[n] = 0;
    stamp(t, 40);
    swprintf(j->folder, MAX_PATH, L"%s\\Full backup Wave Fiber %hs %s", dir, n ? sn : "ONU", t);
    BOOL saved = CreateDirectoryW(j->folder, NULL);
    char info[3000];
    int o = sprintf(info, "Wave Fiber ONU %s\r\nRunning from bank %d\r\nfull-flash-16MiB.bin is the whole chip; the mtd files are its parts.\r\n"
                    "The files named after a firmware are that bank's image: ONU Flasher can flash them again.\r\n"
                    "Private: the whole chip holds this ONU's identity. Never write it to another ONU.\r\n\r\nMD5\r\n", j->sn, j->run);
    for (int i = 0; saved && i < WAVE_NPARTS; i++) {
        swprintf(path, MAX_PATH + 64, L"%s\\mtd%d-%hs.bin", j->folder, j->mtd[i], WAVE_PARTS[i].name);
        saved = saveFile(path, img + WAVE_PARTS[i].off, WAVE_PARTS[i].size);
        o += sprintf(info + o, "%s  mtd%d-%s.bin\r\n", md5[i], j->mtd[i], WAVE_PARTS[i].name);
    }
    swprintf(path, MAX_PATH + 64, L"%s\\full-flash-16MiB.bin", j->folder);
    saved = saved && saveFile(path, img, WAVE_FLASH_SIZE);
    swprintf(path, MAX_PATH + 64, L"%s\\about.txt", j->folder);
    saved = saved && saveFile(path, info, o);
    for (int b = 0; saved && b < 2; b++) {                       // a bank that holds no whole firmware has no image
        Image im;
        if (!waveImgFromBank(img + WAVE_PARTS[4 + 2 * b].off, img + WAVE_PARTS[5 + 2 * b].off, j->bank[b].ver, &im)) saved = saveImage(j->folder, b, &im, path);
        imgFree(&im);
    }
    if (!saved) { fail(j, L"Couldn't save the backup in %s. Nothing was changed on the ONU.", j->folder); goto end; }
    ok = TRUE;
end:
    free(img);
    return ok;
}

// one bank's firmware, read and checked
static BOOL waveReadBank(Job* j, int b, int from, int to, Image* im) {
    BYTE *k = (BYTE*)malloc(WAVE_K_MAX), *r = (BYTE*)malloc(WAVE_R_MAX);
    char md5[33];
    wchar_t t[80];
    BOOL ok = FALSE;
    memset(im, 0, sizeof *im);
    swprintf(t, 80, L"Reading the firmware in bank %d…", b);
    say(j, from, t);
    if (k && r && waveReadPart(j, 4 + 2 * b, k, md5)) {
        say(j, (from + to) / 2, t);
        if (waveReadPart(j, 5 + 2 * b, r, md5)) {
            const wchar_t* why = waveImgFromBank(k, r, j->bank[b].ver, im);
            ok = why ? fail(j, L"%s Nothing was changed.", why) : TRUE;
        }
    } else if (!k || !r) fail(j, L"Out of memory.");
    free(k); free(r);
    return ok;
}
static void waveSaveBank(Job* j) {
    Image im;
    wchar_t dir[MAX_PATH], path[MAX_PATH];
    if (!backupDir(j, dir) || !waveReadBank(j, j->target, 10, 90, &im)) return;
    {
        if (!saveImage(dir, j->target, &im, path)) fail(j, L"Couldn't save the image in %s.", dir);
        else swprintf(j->msg, 1000, L"Backed up and checked: %s %hs from bank %d.\n%s\nTo restore it, choose this file as the image and flash it.", kindName(D_WAVE, im.kind), im.ver, j->target, path);
    }
    imgFree(&im);
}

// ---------- restart, and wait for WaveOS ----------
static const char WAVE_SCRIPT_REBOOT[] = "{\n" WAVE_SETPATH "( sleep 2; reboot ) >/dev/null 2>&1 </dev/null &\necho OK\nexit 0\n}\n";


// WaveOS on trial: the SSH logins made here are the sign-in it waits for. Wait until it made its bank the one that starts.
static const char WAVE_SCRIPT_TRIAL[] = "{\n" WAVE_SETPATH
    "echo \"STATE $(cat /run/onu-trial 2>/dev/null)\"\n"
    "onu-update status 2>/dev/null </dev/null | sed -n 's/^COMMITTED=/COMMITTED /p'\n"
    "p=$(pon 2>/dev/null </dev/null)\n"
    "case \"$p\" in *' O5 '*) echo 'FIBER up' ;; *) echo 'FIBER down' ;; esac\n"
    "exit 0\n}\n";
static BOOL waveWentBack(Job* j) {
    j->gone = TRUE; j->known = FALSE;
    return fail(j, L"WaveOS was not kept: the ONU went back to the firmware it ran before. Click Check with that firmware's username and password (Ubiquiti: usually ubnt).");
}
static BOOL waveWaitKept(Job* j) {
    wchar_t lim[16];
    ULONGLONG t0 = GetTickCount64(), limit = GetEnvironmentVariableW(L"ONUFLASH_WAIT", lim, 16) ? (ULONGLONG)_wtoi(lim) * 1000 : 330000;
    BOOL fiber = TRUE;
    int lost = 0;
    say(j, 90, L"Signed in. Waiting for WaveOS to keep itself…");
    while (GetTickCount64() - t0 < limit) {
        Res r;
        char v[40], want[4] = { (char)('0' + j->run), 0 };
        if (script(j, WAVE_SCRIPT_TRIAL, 30000, &r)) {
            lost = 0;
            outVal(r.out, "COMMITTED", v, sizeof v);
            BOOL kept = !strcmp(v, want);
            if (outVal(r.out, "FIBER", v, sizeof v)) fiber = !strcmp(v, "up");
            outVal(r.out, "STATE", v, sizeof v);
            resFree(&r);
            if (kept) { j->settled = TRUE; j->trial = FALSE; return TRUE; }
            if (!strcmp(v, "failed")) break;                     // it restarts now
            say(j, 90 + (int)min(9, (GetTickCount64() - t0) / 35000), fiber ? L"Signed in. Waiting for WaveOS to keep itself…" : L"Signed in. WaveOS waits for the fiber to come online…");
        } else {                                                 // one lost connection is no proof
            resFree(&r);
            j->err = FALSE;
            if (++lost >= 2 && !reefAnswers(j)) return waveWentBack(j);
        }
        Sleep(2000);
    }
    j->known = FALSE;
    return fail(j, L"WaveOS did not keep itself%s. It goes back to the other bank by itself about 5 minutes after its start. Click Check in a few minutes.",
                fiber ? L"" : L": the fiber is not online");
}

// The ONU was told to try WaveOS in bank j->target: restart it and see it come up.
static BOOL waveRestartReef(Job* j, const char* ver) {
    Res res;
    wchar_t host[128], lim[16], kept[MAX_PATH + 20] = L"";
    bareHost(j, host, 128);
    if (j->folder[0]) swprintf(kept, MAX_PATH + 20, L"\nBackup: %s", j->folder);
    say(j, 85, L"Restarting the ONU into WaveOS…");
    BOOL sent = script(j, WAVE_SCRIPT_REBOOT, 30000, &res);
    resFree(&res);
    j->known = FALSE;
    if (!sent) return fail(j, L"WaveOS is ready, but the ONU did not take the restart. Unplug its power for 10 seconds: it then starts WaveOS on trial.%s", kept);
    ULONGLONG t0 = GetTickCount64(), limit = GetEnvironmentVariableW(L"ONUFLASH_WAIT", lim, 16) ? (ULONGLONG)_wtoi(lim) * 1000 : 240000;
    BOOL up = FALSE, down = !j->reef;                            // a WaveOS that answers before it went down is the old one
    while (!up && GetTickCount64() - t0 < limit) {
        int sec = (int)((GetTickCount64() - t0) / 1000);
        sayWait(j, 88 + min(10, sec / 12), L"WaveOS", t0);
        BOOL a = reefAnswers(j);
        if (!a) down = TRUE;
        up = a && down;
        if (!up) Sleep(down ? 1500 : 400);
    }
    if (!up) return fail(j, L"WaveOS did not answer at %s. The ONU goes back to the firmware it ran before by itself, within about 6 minutes of the restart. Click Check after that.%s", host, kept);
    if (j->reef) {                                               // the password carries over: see which bank came up
        int want = j->target;
        for (int i = 0; i < 6; i++) { j->err = FALSE; if (waveCheck(j)) break; Sleep(2500); }
        if (j->err || !j->known) return fail(j, L"WaveOS answers again, but SSH does not yet. Click Check in a minute.%s", kept);
        if (j->run != want) return fail(j, L"The ONU came back in bank %d: bank %d did not start.%s", j->run, want, kept);
        if (j->trial && !waveWaitKept(j)) return FALSE;
        swprintf(j->msg, 1000, L"WaveOS %hs runs from bank %d, and the ONU starts it from now on.%s", ver, want, kept);
        return TRUE;
    }
    // from WaveOS v0.4 on it keeps itself once this app reached it, with no sign-in
    char trial[16] = "";
    reefHealth(j, trial);
    BOOL self = trial[0] != 0, stays = FALSE;
    int lost = 0;
    t0 = GetTickCount64(); limit = GetEnvironmentVariableW(L"ONUFLASH_WAIT", lim, 16) ? limit : 330000;
    while (self && !stays && GetTickCount64() - t0 < limit) {
        say(j, 98, L"WaveOS runs. Checking that it stays reachable, then it is kept. This can take a few minutes…");
        char now[16] = "";
        if (reefHealth(j, now)) {
            lost = 0;
            stays = !strcmp(now, "committed");
            if (now[0]) strcpy(trial, now);
            if (!strcmp(now, "failed")) break;
        } else if (++lost >= 20) break;
        if (!stays) Sleep(1500);
    }
    if (self && !stays) return fail(j, L"WaveOS started, but it was not kept: it could not be reached, or the fiber was not online. The ONU goes back to the firmware it ran before by itself. Click Check in a few minutes.%s", kept);
    if (!j->noOpen) {
        wchar_t url[200];
        swprintf(url, 200, wcschr(host, L':') ? L"https://[%s]/" : L"https://%s/", host);
        ShellExecuteW(NULL, L"open", url, NULL, NULL, SW_SHOWNORMAL);
    }
    if (stays) {
        swprintf(j->msg, 1000, L"WaveOS %hs runs, and the ONU starts it from now on.\nIts page is https://%s: the user is admin. If you haven't set a password yet, the page asks for one.%s", ver, host, kept);
        return TRUE;
    }
    j->keep = TRUE;
    SYSTEMTIME st;
    FILETIME ft;
    GetLocalTime(&st);
    SystemTimeToFileTime(&st, &ft);
    ULONGLONG by = ((ULONGLONG)ft.dwHighDateTime << 32 | ft.dwLowDateTime) + 4ULL * 60 * 10000000;   // of about 5 minutes from its start
    ft.dwLowDateTime = (DWORD)by; ft.dwHighDateTime = (DWORD)(by >> 32);
    FileTimeToSystemTime(&ft, &st);
    // a sign-in on the page counts from WaveOS v0.3 on
    int a = 1, m = 0;
    BOOL page = sscanf(ver, "v%d.%d", &a, &m) == 2 && a == 0 && m >= 3;
    swprintf(j->msg, 1000, L"WaveOS %hs is running, on trial. To keep it, %stype your WaveOS password above and click Keep WaveOS before %02d:%02d.\n"
             L"First time? Open https://%s and set your password first%s.%s", ver, page ? L"sign in on its page, or " : L"", st.wHour, st.wMinute, host,
             page ? L"" : L" (original ReefOS: sign in there as root / admin)", kept);
    return TRUE;
}

// ---------- flash ----------
// %d etc. in this order: see flashStock()
static const char WAVE_SCRIPT_WRITE[] =
    "{\n"
    "RUN=%d; FREE=%d; K=%d; R=%d; KB=%d; RB=%d; KM=%s; RM=%s; ROOT=%d; TRY=%d\n"
    "fail() { rm -f /tmp/wff.k /tmp/wff.r; echo \"ERR $1\"; exit 1; }\n"
    "get() { nv getenv $1 2>/dev/null </dev/null | sed -n \"s/^$1=//p\"; }\n"
    "put() { nv setenv $1 $2 >/dev/null 2>&1 </dev/null; [ \"$(get $1)\" = \"$2\" ] || fail \"the boot loader setting $1 was not saved\"; }\n"
    "sum() { md5sum < $1 | cut -d' ' -f1; }\n"
    // everything again, on the ONU itself, right before the first write
    "case \" $(cat /proc/cmdline) \" in *\" root=31:$ROOT \"*) ;; *) fail 'another bank is running now' ;; esac\n"
    "grep -q \"^mtd$K: 00200000 00001000 \\\"k$FREE\\\"\\$\" /proc/mtd || fail 'the flash layout is different'\n"
    "grep -q \"^mtd$R: 00530000 00001000 \\\"r$FREE\\\"\\$\" /proc/mtd || fail 'the flash layout is different'\n"
    "[ \"$(get sw_commit)\" = $RUN ] && [ \"$(get sw_tryactive)\" = 2 ] || fail 'a firmware change is under way'\n"
    "[ \"$(sum /tmp/wff.k)\" = $KM ] && [ \"$(sum /tmp/wff.r)\" = $RM ] || fail 'the firmware did not arrive intact'\n"
    "put sw_valid$FREE 0\n"
    "one() {\n"                                                  // file, mtd number, blocks, md5
    "  flash_erase -q /dev/mtd$2 0 $3 >/dev/null 2>&1 </dev/null || fail 'erasing the bank failed'\n"
    "  cp $1 /dev/mtd$2 || fail 'writing the bank failed'\n"
    "  [ \"$(dd if=/dev/mtd$2 bs=4096 count=$3 2>/dev/null | md5sum | cut -d' ' -f1)\" = $4 ] || fail 'the bank does not read back right'\n"
    "}\n"
    "one /tmp/wff.k $K $KB $KM\n"
    "one /tmp/wff.r $R $RB $RM\n"
    "rm -f /tmp/wff.k /tmp/wff.r\n"
    "put sw_version$FREE %s\n"
    "put sw_valid$FREE 1\n"
    "if [ $TRY = 1 ]; then\n"
    "  put onu_trial $FREE\n"
    "  put sw_tryactive $FREE\n"                                 // last: from here the next start tries the new bank
    "fi\n"
    "echo OK\n"
    "exit 0\n"
    "}\n";

// from the Ubiquiti firmware: with its own tools, whole 4 KiB blocks
static BOOL waveFlashStock(Job* j, const Image* im) {
    Res res = { 0 };
    char s[4500], v[300], md5[2][33];
    int fr = j->target, blocks[2];
    BYTE* f[2] = { NULL, NULL };
    size_t n[2];
    BOOL ok = FALSE;
    if (j->memKB < (int)((im->kn + im->rn) / 1024) + 8000)
        return fail(j, L"The ONU has too little free memory (%d KB). Restart it, then try again. Nothing was changed.", j->memKB);
    for (int i = 0; i < 2; i++) {
        size_t len = i ? im->rn : im->kn;
        blocks[i] = (int)((len + WAVE_BLK - 1) / WAVE_BLK);
        n[i] = (size_t)blocks[i] * WAVE_BLK;
        if (!(f[i] = (BYTE*)malloc(n[i]))) { fail(j, L"Out of memory."); goto end; }
        memset(f[i], 0xFF, n[i]);
        memcpy(f[i], im->p + WAVE_HDR + (i ? im->kn : 0), len);
        if (!hashHex(BCRYPT_MD5_ALGORITHM, f[i], n[i], md5[i])) { fail(j, L"Windows couldn't make a checksum."); goto end; }
    }
    say(j, 52, L"Sending the firmware to the ONU's memory…");
    if (!ssh(j, L"cat > /tmp/wff.k", f[0], n[0], 120000, &res)) goto end;
    resFree(&res);
    say(j, 60, L"Sending the firmware to the ONU's memory…");
    if (!ssh(j, L"cat > /tmp/wff.r", f[1], n[1], 120000, &res)) goto end;
    resFree(&res);
    swprintf(j->msg, 1000, L"Writing bank %d. Don't unplug the ONU…", fr);
    say(j, 68, j->msg);
    snprintf(s, sizeof s, WAVE_SCRIPT_WRITE, j->run, fr, 4 + 2 * fr, 5 + 2 * fr, blocks[0], blocks[1], md5[0], md5[1], 5 + 2 * j->run, im->kind == K_REEF, im->ver);
    if (!script(j, s, 300000, &res)) {
        wchar_t why[1000];
        wcscpy(why, j->msg);
        fail(j, L"%.500s\nThe firmware the ONU runs now was not touched. Check the ONU, then try again.", why);
        goto end;
    }
    if (!outVal(res.out, "OK", v, sizeof v)) {
        outVal(res.out, "ERR", v, sizeof v);
        fail(j, L"Not flashed: %hs. The ONU keeps running its current firmware.", v[0] ? v : "the ONU gave no answer");
        goto end;
    }
    ok = TRUE;
end:
    resFree(&res);
    free(f[0]); free(f[1]);
    return ok;
}

// from WaveOS: its own onu-update takes the file as it is, checks it, writes it and reads it back
static BOOL waveFlashReef(Job* j, const Image* im) {
    Res res = { 0 };
    wchar_t cmd[120], why[1000];
    char want[24], v[80];
    swprintf(cmd, 120, L"PATH=/sbin:/usr/sbin:/bin:/usr/bin onu-update write - %d", j->target);
    swprintf(why, 1000, L"Writing bank %d. Don't unplug the ONU…", j->target);
    say(j, 55, why);
    if (!ssh(j, cmd, im->p, im->n, 300000, &res)) {
        wcscpy(why, j->msg);
        resFree(&res);
        return fail(j, L"%.500s\nThe firmware the ONU runs now was not touched. Check the ONU, then try again.", why);
    }
    sprintf(want, "BANK=%d\n", j->target);
    BOOL ok = res.code == 0 && strstr(res.out, want);
    if (!ok) fail(j, L"Not flashed. The ONU keeps running its current firmware.\n%.300hs", res.err[0] ? res.err : "It gave no answer.");
    else if (im->kind == K_REEF) {
        const char* g = strstr(res.out, "SIGNATURE=");
        if (g) sscanf(g + 10, "%79s", v); else strcpy(v, "");
        j->unsignedImg = strcmp(v, "valid") != 0;
        resFree(&res);
        char s[200];
        sprintf(s, "{\n" WAVE_SETPATH "onu-update try %d </dev/null 2>&1\nexit 0\n}\n", j->target);
        sprintf(want, "NEXT=%d", j->target);
        ok = script(j, s, 40000, &res);
        if (ok && !strstr(res.out, want)) ok = fail(j, L"The image is in bank %d, but WaveOS won't start it: %.300hs", j->target, res.out);
    }
    resFree(&res);
    return ok;
}

static void waveFlash(Job* j) {
    Image im;
    const wchar_t* why = imgLoad(j->file, &im);
    if (!why && im.dev != D_WAVE) { imgFree(&im); why = L"This file is for another ONU."; }
    if (why) { fail(j, L"%s Nothing was changed on the ONU.", why); return; }
    if (j->target == j->run) fail(j, L"Bank %d is running, so it can't be overwritten. Choose the other bank.", j->run);
    else if (waveIsSettled(j) && (j->noBackup || waveBackup(j)) && (j->reef ? waveFlashReef(j, &im) : waveFlashStock(j, &im))) {
        if (im.kind == K_REEF) waveRestartReef(j, im.ver);
        else {                                                   // it can't confirm a trial, so it starts only when asked to
            Bank* b = &j->bank[j->target];
            b->kind = im.kind; b->cut = FALSE;
            strcpy(b->ver, im.ver);
            swprintf(j->msg, 1000, L"Ubiquiti %hs is in bank %d, written and checked. The ONU still runs bank %d.\nTo use it, click Boot this bank next to bank %d.%s%s", im.ver, j->target, j->run, j->target, j->folder[0] ? L"\nBackup: " : L"", j->folder);
        }
    }
    imgFree(&im);
}

// ---------- start the firmware in the other bank ----------
static void waveStartBank(Job* j) {
    Bank* b = &j->bank[j->target];
    Image im = { 0 };
    Res r = { 0 };
    char s[900], v[300];
    int t = j->target;
    if (t == j->run) { fail(j, L"Bank %d is already running.", t); return; }
    if (b->kind == K_EMPTY || b->cut) { fail(j, L"Bank %d holds no whole firmware. Nothing was changed.", t); return; }
    // away from a WaveOS on trial, back to the Ubiquiti firmware, is always allowed
    if (!(j->reef && b->kind == K_STOCK) && !waveIsSettled(j)) return;
    if (!waveReadBank(j, t, 10, 60, &im)) return;                    // a bank that does not check out is never started
    char ver[64];
    strcpy(ver, im.ver);
    imgFree(&im);
    say(j, 70, L"Choosing the bank…");
    if (j->reef && b->kind == K_REEF) sprintf(s, "{\n" WAVE_SETPATH "o=$(onu-update try %d 2>&1 </dev/null)\ncase \"$o\" in *NEXT=%d*) echo OK ;; *) echo \"ERR $o\" ;; esac\nexit 0\n}\n", t, t);
    // "onu-update return" does not know the Wave's Ubiquiti banks: it looks for their system inside the kernel's partition
    else if (j->reef) sprintf(s, "{\n" WAVE_SETPATH "o=$(onu-update env sw_commit=%d sw_tryactive=2 onu_trial= 2>&1 </dev/null)\n"
        "[ \"$(onu-update env sw_commit 2>/dev/null </dev/null)\" = sw_commit=%d ] && echo OK || echo \"ERR $o\"\nexit 0\n}\n", t, t);
    else sprintf(s, "{\nget() { nv getenv $1 2>/dev/null </dev/null | sed -n \"s/^$1=//p\"; }\n"
        "put() { nv setenv $1 $2 >/dev/null 2>&1 </dev/null; [ \"$(get $1)\" = \"$2\" ] || { echo \"ERR the boot loader setting $1 was not saved\"; exit 0; }; }\n"
        "%s %d\nput %s %d\necho OK\nexit 0\n}\n", b->kind == K_REEF ? "put onu_trial" : "put sw_tryactive", b->kind == K_REEF ? t : 2,
        b->kind == K_REEF ? "sw_tryactive" : "sw_commit", t);
    BOOL ok = script(j, s, 40000, &r);
    if (ok && !outVal(r.out, "OK", v, sizeof v)) { outVal(r.out, "ERR", v, sizeof v); ok = fail(j, L"Not switched: %hs", v[0] ? v : "the ONU gave no answer"); }
    resFree(&r);
    if (!ok) return;
    if (b->kind == K_REEF) { waveRestartReef(j, ver); return; }
    say(j, 85, L"Restarting the ONU…");
    ok = script(j, WAVE_SCRIPT_REBOOT, 30000, &r);
    resFree(&r);
    j->known = FALSE;
    if (!ok) fail(j, L"Bank %d is chosen, but the ONU did not take the restart. Unplug its power for 10 seconds.", t);
    else swprintf(j->msg, 1000, L"The ONU is restarting into Ubiquiti %hs in bank %d. It's back in about two minutes, with its own username and password (usually ubnt).", ver, t);
}

static void waveRunJob(Job* j) {
    BOOL keep = j->keep;
    if (keep && !reefAnswers(j)) { Sleep(2000); if (!reefAnswers(j)) { waveWentBack(j); return; } }
    BOOL ok = waveCheck(j);
    j->keep = keep && !ok;                                       // still to be done
    if (ok) {
        if (j->op == OP_CHECK && j->trial) {
            if (waveWaitKept(j)) swprintf(j->msg, 1000, L"WaveOS %hs is kept: the ONU starts it from bank %d from now on.\nBank %d still holds %s %hs.",
                j->bank[j->run].ver, j->run, 1 - j->run, kindName(D_WAVE, j->bank[1 - j->run].kind), j->bank[1 - j->run].ver);
        }
        else if (j->op == OP_CHECK) {
            wchar_t a[160], b[160];
            bankText(j, 0, a, 160); bankText(j, 1, b, 160);
            swprintf(j->msg, 1000, L"%s\n%s\n%s", a, b, j->settled ? L"To switch, click Boot this bank. To install an image, choose the file and click Flash."
                : L"The ONU is in the middle of a firmware change. Restart it before you flash.");
        }
        else if (j->op == OP_SAVE) waveSaveBank(j);
        else if (j->op == OP_START) waveStartBank(j);
        else waveFlash(j);
    }
}
