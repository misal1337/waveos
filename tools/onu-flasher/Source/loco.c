// The Ubiquiti UFiber Loco: what is read and written on it, and how.
//
// On the ONU everything is done by one small program of ours, loco-boot (its source: locoos/src/bank.c), which this
// app carries and puts in the ONU's memory. It writes only the bank that does not run, and never the boot loader,
// which Ubiquiti's own updater writes at every update. LocoOS is started once, on trial: it stays when the fiber is up and
// somebody on the LAN reached it, this app for one; else the bank that runs now starts again within about 5 minutes.
// Ubiquiti's firmware cannot do that, so it is only started when asked to, and then for good.

typedef struct { const char* name; unsigned size; BOOL moving; } LOCO_Part;
// the Loco's flash, by the names its kernel gives the parts; moving: may change while the ONU runs
static const LOCO_Part LOCO_PARTS[] = {
    { "nvram", 0x100000 }, { "sec", 0x10000 }, { "data", 0x400000, TRUE }, { "image", 0x3d00000 }, { "image_update", 0x3d00000 },
};
#define LOCO_NPARTS ((int)(sizeof LOCO_PARTS / sizeof LOCO_PARTS[0]))
enum { P_NVRAM, P_SEC, P_DATA, P_RUN, P_OTHER };

// ---------- images: Ubiquiti's own form ----------
//   0x40 bytes "UBNT" and the version, 8 blocks of the boot loader (never written by this app), the start file's block, the boot
//   file system, and a UBI volume with the root file system; blocks of 128 KiB; 20 bytes with the CRC32 of all before.
//   LocoOS's images are signed in the last 64 bytes of the last block: "LocoOS", its version.
#define LOCO_HDR 0x40
#define LOCO_PEB 0x20000
#define LOCO_DOFF 4096
#define LOCO_LEB (LOCO_PEB - LOCO_DOFF)
#define LOCO_LOADER 8
#define LOCO_TAILN 20
#define LOCO_IMG_MAX (32u << 20)
static const BYTE LOCO_TRAILER[16] = { 0, 0, 0x57, 0x32, 0, 0, 0x68, 0x48, 0, 0, 0, 3, 0, 0, 0x80, 2 };



// the directory entry of the start file, "cferam.NNN", in a block of the boot file system
static BYTE* locoStartEntry(BYTE* b) {
    BYTE* found = NULL;
    unsigned best = 0;
    for (unsigned o = 0; o + 12 <= LOCO_PEB; ) {
        BYTE* n = b + o;
        unsigned len = rd32(n + 4);
        if (n[0] != 0x19 || n[1] != 0x85 || len < 12 || len > LOCO_PEB - o) break;
        if (n[2] == 0xE0 && n[3] == 1 && len >= 0x32 && n[0x1C] == 10 && !memcmp(n + 0x28, "cferam.", 7) && rd32(n + 0x14) && rd32(n + 0x10) > best) { best = rd32(n + 0x10); found = n; }
        o += (len + 3) & ~3u;
    }
    return found;
}

// NULL when im->p is a whole image for this ONU; else what is wrong with it
static const wchar_t* locoImgCheck(Image* im) {
    BYTE* p = im->p;
    im->dev = D_LOCO;
    if (im->n < LOCO_HDR + 64 || memcmp(p, "UBNT", 4)) return L"This isn't a firmware image for the UFiber Loco. For LocoOS, choose the .bin file from its download.";
    char name[60];
    lstrcpynA(name, (const char*)p + 8, 56);
    if (memcmp(name, "UF_LOCO.bcm96848.v", 18)) return L"This image is for another device, not the UFiber Loco.";
    if (im->n < LOCO_HDR + (LOCO_LOADER + 4) * (size_t)LOCO_PEB + LOCO_TAILN || (im->n - LOCO_HDR - LOCO_TAILN) % LOCO_PEB || memcmp(p + im->n - 16, LOCO_TRAILER, 16)) return L"This image is damaged: its size is wrong. Download it again.";
    if (crcUbi(p, im->n - LOCO_TAILN) != rd32(p + im->n - LOCO_TAILN)) return L"This image is damaged: its checksum is wrong. Download it again.";
    if (!locoStartEntry(p + LOCO_HDR + LOCO_LOADER * LOCO_PEB)) return L"This image has another layout, which this app doesn't know.";
    const char* sig = (const char*)p + im->n - LOCO_TAILN - 64;
    if (!memcmp(sig, "LocoOS", 7) && !sig[63] && sig[7]) { im->kind = K_REEF; plain(im->ver, 60, sig + 7); }
    else { im->kind = K_STOCK; plain(im->ver, 60, name + 17); }
    if (!im->ver[0]) strcpy(im->ver, "unknown");
    return NULL;
}

// An image from a bank as it is in the flash, and the boot loader's blocks of the nvram partition. What the ONU
// keeps between them, its serial number and address among it, stays out of the image.
static const wchar_t* locoImgFromBank(const BYTE* raw, size_t n, const BYTE* nvram, const char* base, Image* im) {
    static const wchar_t bad[] = L"The firmware in this bank is damaged.";
    const wchar_t* why = bad;
    int blocks = (int)(n / LOCO_PEB), start = -1, tag = -1, ubi = -1, legs = 0;
    const BYTE **leb = NULL, *vt = NULL;
    unsigned long long *sq = NULL, vtSq = 0;
    memset(im, 0, sizeof *im);
    for (int b = 0; b < 8 && start < 0; b++) if (locoStartEntry((BYTE*)raw + (size_t)b * LOCO_PEB)) start = b;
    if (start < 0) return L"This bank holds no firmware.";
    for (int b = 9; b < blocks && b < 64 && tag < 0; b++) if (!memcmp(raw + (size_t)b * LOCO_PEB + LOCO_PEB - 0x100, "BcmFs-ubifs", 11)) tag = b;
    if (tag < 0) return bad;
    leb = (const BYTE**)calloc(blocks, sizeof *leb); sq = (unsigned long long*)calloc(blocks, sizeof *sq);
    if (!leb || !sq) { why = L"Out of memory."; goto end; }
    for (int b = tag + 1; b < blocks; b++) {
        const BYTE *e = raw + (size_t)b * LOCO_PEB, *v = e + 2048;
        if (memcmp(e, "UBI#", 4) || crcUbi(e, 60) != rd32(e + 60)) continue;
        if (ubi < 0) ubi = b;
        if (memcmp(v, "UBI!", 4) || crcUbi(v, 60) != rd32(v + 60)) continue;
        unsigned vol = rd32(v + 8), l = rd32(v + 12);
        unsigned long long s = (unsigned long long)rd32(v + 40) << 32 | rd32(v + 44);
        if (vol == 0x7FFFEFFF && l == 0 && (!vt || s >= vtSq)) { vt = e + LOCO_DOFF; vtSq = s; }
        if (vol == 0 && l < (unsigned)blocks && (!leb[l] || s >= sq[l])) { leb[l] = e + LOCO_DOFF; sq[l] = s; }
    }
    if (!vt || !leb[0] || memcmp(leb[0], "hsqs", 4)) goto end;
    unsigned long long used = 0;
    for (int i = 7; i >= 0; i--) used = used << 8 | leb[0][40 + i];
    if (used < 96 || used > LOCO_IMG_MAX) goto end;
    legs = (int)((used + LOCO_LEB - 1) / LOCO_LEB);
    // the signature may have needed a block of its own
    if (legs < blocks && leb[legs] && !memcmp(leb[legs] + LOCO_LEB - 64, "LocoOS", 7)) legs++;
    for (int l = 0; l < legs; l++) if (!leb[l]) goto end;
    im->n = LOCO_HDR + (size_t)(LOCO_LOADER + 1 + (tag - 8) + 2 + legs) * LOCO_PEB + LOCO_TAILN;
    if (!(im->p = (BYTE*)malloc(im->n))) { why = L"Out of memory."; goto end; }
    BYTE* o = im->p;
    memset(o, 0, LOCO_HDR);
    memcpy(o, "UBNT\0\x3a\x03-UF_LOCO.bcm96848.", 25);
    lstrcpynA((char*)o + 25, base[0] ? base : "v0", LOCO_HDR - 25);
    o += LOCO_HDR;
    memcpy(o, nvram, LOCO_LOADER * LOCO_PEB);
    memset(o + 0x580, 0xFF, 0x400);
    o += LOCO_LOADER * LOCO_PEB;
    memcpy(o, raw + (size_t)start * LOCO_PEB, LOCO_PEB);
    BYTE* e = locoStartEntry(o);
    memcpy(e + 0x2F, "000", 3);
    wr32(e + 0x24, crcRun(0, e + 0x28, 10));
    o += LOCO_PEB;
    memcpy(o, raw + (size_t)9 * LOCO_PEB, (size_t)(tag - 8) * LOCO_PEB);
    o += (size_t)(tag - 8) * LOCO_PEB;
    BYTE ec[64], rec[172];
    memcpy(ec, raw + (size_t)ubi * LOCO_PEB, 64);
    memset(ec + 8, 0, 8);
    wr32(ec + 60, crcUbi(ec, 60));
    memcpy(rec, vt, 172);
    wr32(rec, legs); rec[13] = 0; rec[144] = 1;                  // its blocks, no update under way, and it grows at the first start
    wr32(rec + 168, crcUbi(rec, 168));
    for (int l = -2; l < legs; l++, o += LOCO_PEB) {
        BYTE* v = o + 2048;
        memset(o, 0xFF, LOCO_PEB);
        memcpy(o, ec, 64);
        memset(v, 0, 64);
        memcpy(v, "UBI!\1\1\0", 7); v[7] = l < 0 ? 5 : 0;
        wr32(v + 8, l < 0 ? 0x7FFFEFFF : 0); wr32(v + 12, l < 0 ? l + 2 : l);
        wr32(v + 60, crcUbi(v, 60));
        memcpy(o + LOCO_DOFF, l < 0 ? vt : leb[l], LOCO_LEB);
        if (l < 0) memcpy(o + LOCO_DOFF, rec, 172);
    }
    wr32(o, crcUbi(im->p, im->n - LOCO_TAILN));
    memcpy(o + 4, LOCO_TRAILER, 16);
    why = locoImgCheck(im) ? bad : NULL;
end:
    free(leb); free(sq);
    if (why) imgFree(im);
    return why;
}

// ---------- check: is this a Loco, which bank runs, and what is in both ----------
#define LOCO_TOOL_DIR "/var/onu-flasher"
#define LOCO_TOOL LOCO_TOOL_DIR "/loco-boot"
static const void* locoToolOf(DWORD* n) {                            // the program for the ONU, carried in this exe
    HRSRC r = FindResourceW(NULL, MAKEINTRESOURCEW(2), RT_RCDATA);
    *n = r ? SizeofResource(NULL, r) : 0;
    return r ? LockResource(LoadResource(NULL, r)) : NULL;
}
static BOOL locoCheck(Job* j) {
    Res r;
    DWORD n = 0;
    const void* t = locoToolOf(&n);
    if (!t) return fail(j, L"This app is damaged. Download it again.");
    // a small file system in memory of its own, as /var has little room
    if (!ssh(j, L"[ -e /etc/UBNTUF_LOCO ] || { echo DEVICE other; echo DONE; exit 0; }; mkdir -p " LOCO_TOOL_DIR "; [ -e " LOCO_TOOL " ] || mount -t tmpfs -o size=1m tmpfs " LOCO_TOOL_DIR "; "
                L"rm -f " LOCO_TOOL "; cat > " LOCO_TOOL " && chmod 755 " LOCO_TOOL " && " LOCO_TOOL " info; exit 0", t, n, 60000, &r)) { resFree(&r); return FALSE; }
    char v[128], num[2][16], st[8], bk[8];
    BOOL ok = FALSE;
    outVal(r.out, "DEVICE", v, sizeof v);
    if (!strcmp(v, "other")) { fail(j, L"This isn't a UFiber Loco. Nothing was changed."); goto end; }
    if (strcmp(v, "loco") || !outVal(r.out, "DONE", v, sizeof v)) { fail(j, L"The ONU's answer was cut short. Try again. Nothing was changed.\n%.200hs", r.err); goto end; }
    outVal(r.out, "RUNNING", num[0], 16); outVal(r.out, "OTHER", num[1], 16);
    outVal(r.out, "SPI", j->spi, sizeof j->spi);
    outVal(r.out, "STATE", st, sizeof st); outVal(r.out, "BANK", bk, sizeof bk);
    int mine = atoi(num[0]), theirs = atoi(num[1]);
    if (!num[0][0] || mine < 0 || !num[1][0] || theirs == -2 || (strcmp(bk, "0") && strcmp(bk, "1")) || !strchr("012", st[0]) || !st[0]) { fail(j, L"Couldn't tell which firmware bank is running. Nothing was changed."); goto end; }
    j->run = bk[0] - '0';
    j->trial = st[0] == '1' && mine > theirs && theirs >= 0;
    // 999: LocoOS 0.1 kept itself in a way that gave the other bank this number; the ONU's program puts it right before it works
    j->settled = theirs < 0 ? st[0] != '2' : (theirs == 999 && mine > 0 && st[0] != '2') || (st[0] == '0' && mine > theirs) || (st[0] == '1' && mine < theirs);
    for (int i = 0; i < 2; i++) {
        int b = i ? 1 - j->run : j->run;
        char loco[64];
        outVal(r.out, i ? "OTHER_BASE" : "RUNNING_BASE", v, sizeof v);
        plain(j->base[b], 39, v);
        outVal(r.out, i ? "OTHER_LOCOOS" : "RUNNING_LOCOOS", v, sizeof v);
        plain(loco, 60, v);
        j->bank[b].kind = i && theirs < 0 ? K_EMPTY : loco[0] ? K_REEF : K_STOCK;
        j->bank[b].cut = FALSE;
        strcpy(j->bank[b].ver, loco[0] ? loco : j->base[b]);
    }
    j->known = TRUE;
    ok = TRUE;
end:
    resFree(&r);
    return ok;
}
static BOOL locoIsSettled(Job* j) {
    if (j->settled) return TRUE;
    return fail(j, j->trial ? L"The running firmware is still on trial. Click Check in a few minutes, when it is kept. Then try again. Nothing was changed."
                            : L"The ONU is about to start its other bank. Restart it, then try again. Nothing was changed.");
}

static BOOL locoUnpackDump(const BYTE* d, size_t n, BYTE* to, size_t size) {
    size_t o = 0;
    memset(to, 0xFF, size);
    for (size_t at = 0; at < size; at += LOCO_PEB) {
        if (o + 9 > n || (d[o] != 'B' && d[o] != 'X')) return FALSE;
        const BYTE* map = d + o + 1;
        o += 9;
        for (int p = 0; p < 64; p++) if (map[p / 8] & 0x80 >> p % 8) {
            size_t a = at + (size_t)p * 2048;
            if (o + 2048 > n || a + 2048 > size) return FALSE;
            memcpy(to + a, d + o, 2048);
            o += 2048;
        }
    }
    return o + 5 == n && d[o] == 'E' && rd32(d + o + 1) == crcOf(to, size);
}
// The part as the running firmware has it.
static LOCO_Part locoPartOf(const Job* j, int i) {
    LOCO_Part p = LOCO_PARTS[i];
    if (i == P_SEC && !strcmp(j->spi, "spi_flash")) { p.name = "spi_flash"; p.size = 0x100000; }
    return p;
}
static BYTE* locoReadPart(Job* j, int i) {                           // free() it
    const LOCO_Part part = locoPartOf(j, i), *p = &part;
    size_t size = max(p->size, LOCO_PEB);                             // sec is half a block: the rest reads empty
    BYTE* to = (BYTE*)malloc(size);
    wchar_t cmd[100];
    if (!to) { fail(j, L"Out of memory."); return NULL; }
    swprintf(cmd, 100, L"" LOCO_TOOL " dump %hs", p->name);
    for (int tries = 0; ; tries++) {
        Res r = { 0 };
        if (!ssh(j, cmd, NULL, 0, 300000, &r)) break;
        BOOL same = r.code == 0 && locoUnpackDump((BYTE*)r.out, r.len, to, size), none = r.code != 0 && r.len == 0;
        resFree(&r);
        if (same) return to;
        if (none) { fail(j, L"The running firmware has no readable part called \"%hs\", so the backup can't be complete. Nothing was changed on the ONU.", p->name); break; }
        if (tries >= (p->moving ? 3 : 1)) { fail(j, L"The copy of \"%hs\" did not match the ONU's checksum. Nothing was changed on the ONU.", p->name); break; }
    }
    free(to);
    return NULL;
}


// the flash, part by part, and each bank's firmware as an image that can be flashed again
static BOOL locoBackup(Job* j) {
    BYTE* p[LOCO_NPARTS] = { 0 };
    BOOL ok = FALSE, saved;
    wchar_t dir[MAX_PATH], path[MAX_PATH + 64], t[120];
    if (!backupDir(j, dir)) return FALSE;
    for (int i = 0; i < LOCO_NPARTS; i++) {
        swprintf(t, 120, L"Backing up the ONU: %hs (%d of %d)…", locoPartOf(j, i).name, i + 1, LOCO_NPARTS);
        say(j, 5 + 45 * i / LOCO_NPARTS, t);
        if (!(p[i] = locoReadPart(j, i))) goto end;
    }
    stamp(t, 40);
    swprintf(j->folder, MAX_PATH, L"%s\\Full backup UFiber Loco %s", dir, t);
    saved = CreateDirectoryW(j->folder, NULL);
    char info[2000];
    int o = sprintf(info, "UFiber Loco\r\nRunning from bank %d: \"image\" is that bank, \"image_update\" the other.\r\n"
                    "The files named after a firmware are that bank's image: ONU Flasher can flash them again.\r\n"
                    "Private: nvram, %s and data hold this ONU's identity and its line's password. Never write them to another ONU.\r\n\r\nCRC32\r\n", j->run, locoPartOf(j, P_SEC).name);
    for (int i = 0; saved && i < LOCO_NPARTS; i++) {
        swprintf(path, MAX_PATH + 64, L"%s\\%hs.bin", j->folder, locoPartOf(j, i).name);
        saved = saveFile(path, p[i], locoPartOf(j, i).size);
        o += sprintf(info + o, "%08x  %s.bin\r\n", crcOf(p[i], locoPartOf(j, i).size), locoPartOf(j, i).name);
    }
    swprintf(path, MAX_PATH + 64, L"%s\\about.txt", j->folder);
    saved = saved && saveFile(path, info, o);
    for (int i = 0; saved && i < 2; i++) {                       // a bank that holds no whole firmware has no image
        Image im;
        int b = i ? 1 - j->run : j->run;
        if (!locoImgFromBank(p[P_RUN + i], LOCO_PARTS[P_RUN].size, p[P_NVRAM], j->base[b], &im)) saved = saveImage(j->folder, b, &im, path);
        imgFree(&im);
    }
    if (!saved) { fail(j, L"Couldn't save the backup in %s. Nothing was changed on the ONU.", j->folder); goto end; }
    ok = TRUE;
end:
    for (int i = 0; i < LOCO_NPARTS; i++) { if (p[i]) SecureZeroMemory(p[i], locoPartOf(j, i).size); free(p[i]); }
    return ok;
}

// one bank's firmware, read and checked
static BOOL locoReadBank(Job* j, int b, int from, int to, Image* im) {
    wchar_t t[80];
    BOOL ok = FALSE;
    memset(im, 0, sizeof *im);
    swprintf(t, 80, L"Reading the firmware in bank %d…", b);
    say(j, from, t);
    BYTE* nv = locoReadPart(j, P_NVRAM);
    say(j, from + (to - from) / 8, t);
    BYTE* raw = nv ? locoReadPart(j, b == j->run ? P_RUN : P_OTHER) : NULL;
    if (raw) {
        const wchar_t* why = locoImgFromBank(raw, LOCO_PARTS[P_RUN].size, nv, j->base[b], im);
        ok = why ? fail(j, L"%s Nothing was changed.", why) : TRUE;
    }
    if (nv) SecureZeroMemory(nv, LOCO_PARTS[P_NVRAM].size);
    free(nv); free(raw);
    return ok;
}
static void locoSaveBank(Job* j) {
    Image im;
    wchar_t dir[MAX_PATH], path[MAX_PATH];
    if (!backupDir(j, dir) || !locoReadBank(j, j->target, 10, 90, &im)) return;
    {
        if (!saveImage(dir, j->target, &im, path)) fail(j, L"Couldn't save the image in %s.", dir);
        else swprintf(j->msg, 1000, L"Backed up and checked: %s %hs from bank %d.\n%s\nTo restore it, choose this file as the image and flash it.", kindName(D_LOCO, im.kind), im.ver, j->target, path);
    }
    imgFree(&im);
}


// ---------- restart, and wait for LocoOS ----------
static BOOL locoRestart(Job* j) {
    Res r;
    BOOL ok = ssh(j, L"( sleep 2; " LOCO_TOOL " restart ) >/dev/null 2>&1 </dev/null & echo OK", NULL, 0, 30000, &r) && strstr(r.out, "OK");
    resFree(&r);
    return ok;
}


// The next start is LocoOS's, on trial: restart the ONU, and see it come up and stay.
static BOOL locoRestartReef(Job* j, const char* ver) {
    wchar_t host[128], lim[16], kept[MAX_PATH + 20] = L"";
    int want = j->target, lost = 0;
    bareHost(j, host, 128);
    if (j->folder[0]) swprintf(kept, MAX_PATH + 20, L"\nBackup: %s", j->folder);
    say(j, 86, L"Restarting the ONU into LocoOS…");
    BOOL wasLoco = j->bank[j->run].kind == K_REEF, sent = locoRestart(j);
    j->known = FALSE;
    if (!sent) return fail(j, L"LocoOS is ready, but the ONU did not take the restart. Unplug its power for 10 seconds: it then starts LocoOS on trial.%s", kept);
    ULONGLONG t0 = GetTickCount64(), limit = GetEnvironmentVariableW(L"ONUFLASH_WAIT", lim, 16) ? (ULONGLONG)_wtoi(lim) * 1000 : 270000;
    BOOL up = FALSE, down = !wasLoco, stays = FALSE;             // a LocoOS that answers before it went down is the old one
    while (!up && GetTickCount64() - t0 < limit) {
        int sec = (int)((GetTickCount64() - t0) / 1000);
        sayWait(j, 88 + min(9, sec / 20), L"LocoOS", t0);
        BOOL a = reefAnswers(j);
        if (!a) down = TRUE;
        up = a && down;
        if (!up) Sleep(down ? 1500 : 400);
    }
    if (!up) return fail(j, L"LocoOS did not answer at %s. The ONU goes back to the firmware it ran before by itself, about 5 minutes after its start. Click Check after that. If it is still gone then, unplug its power for 10 seconds.%s", host, kept);
    t0 = GetTickCount64(); limit = GetEnvironmentVariableW(L"ONUFLASH_WAIT", lim, 16) ? limit : 330000;
    while (!stays && GetTickCount64() - t0 < limit) {
        char now[16] = "";
        say(j, 98, L"LocoOS runs. It is kept once the fiber is up and it stayed reachable. This can take a few minutes…");
        if (reefHealth(j, now)) {
            lost = 0;
            stays = !strcmp(now, "committed");
            if (!strcmp(now, "failed")) break;
        } else if (++lost >= 20) break;
        if (!stays) Sleep(1500);
    }
    if (!stays) return fail(j, L"LocoOS started, but it was not kept: it could not be reached, or the fiber was not online. The ONU goes back to the firmware it ran before by itself. Click Check in a few minutes.%s", kept);
    if (wasLoco) {                                               // which bank came up
        for (int i = 0; i < 6; i++) { j->err = FALSE; if (locoCheck(j)) break; Sleep(2500); }
        if (j->err || !j->known) return fail(j, L"LocoOS runs, but SSH does not answer yet. Click Check in a minute.%s", kept);
        if (j->run != want) return fail(j, L"The ONU came back in bank %d: bank %d did not start.%s", j->run, want, kept);
        swprintf(j->msg, 1000, L"LocoOS %hs runs from bank %d, and the ONU starts it from now on.%s", ver, want, kept);
        return TRUE;
    }
    if (!j->noOpen) {
        wchar_t url[200];
        swprintf(url, 200, wcschr(host, L':') ? L"https://[%s]/" : L"https://%s/", host);
        ShellExecuteW(NULL, L"open", url, NULL, NULL, SW_SHOWNORMAL);
    }
    swprintf(j->msg, 1000, L"LocoOS %hs runs, and the ONU starts it from now on.\nIts page is https://%s: the user is admin, with the password you set there. The same login works here.%s", ver, host, kept);
    return TRUE;
}

// ---------- flash ----------
static BOOL locoWriteBank(Job* j, const Image* im) {
    Res r = { 0 };
    wchar_t cmd[200], why[1000];
    char v[300];
    BOOL ok;
    say(j, 52, L"Sending the firmware to the ONU's memory. It checks the image before it writes anything…");
    swprintf(cmd, 200, L"" LOCO_TOOL " write %u %08x", (unsigned)im->n, crcOf(im->p, im->n));
    g_writing = j;
    ok = ssh(j, cmd, im->p, im->n, 420000, &r);
    g_writing = NULL;
    if (!ok) {
        wcscpy(why, j->msg);
        fail(j, L"%.500s\nThe firmware the ONU runs now was not touched. Click Check, then flash again.", why);
    } else if (!outVal(r.out, "ok", v, sizeof v)) {
        const char* e = strstr(r.out, "no: ");
        lstrcpynA(v, e ? e + 4 : r.err[0] ? r.err : "the ONU gave no answer", sizeof v);
        v[strcspn(v, "\r\n")] = 0;
        ok = fail(j, L"Not flashed: %hs. The ONU keeps running its current firmware.", v);
    }
    resFree(&r);
    return ok;
}
static void locoFlash(Job* j) {
    Image im;
    const wchar_t* why = imgLoad(j->file, &im);
    if (!why && im.dev != D_LOCO) { imgFree(&im); why = L"This file is for another ONU."; }
    if (why) { fail(j, L"%s Nothing was changed on the ONU.", why); return; }
    if (j->target == j->run) fail(j, L"Bank %d is running, so it can't be overwritten. Choose the other bank.", j->run);
    else if (locoIsSettled(j) && (j->noBackup || locoBackup(j)) && locoWriteBank(j, &im)) {
        if (im.kind == K_REEF) locoRestartReef(j, im.ver);
        else {                                                   // it can't confirm a trial, so it starts only when asked to
            Res r = { 0 };
            char v[64];
            // the writer left the choice at "the new one once": back to the running bank, now the older of the two
            BOOL ok = ssh(j, L"" LOCO_TOOL " back", NULL, 0, 30000, &r) && r.code == 0 && outVal(r.out, "old", v, sizeof v);
            resFree(&r);
            Bank* b = &j->bank[j->target];
            b->kind = im.kind;
            strcpy(b->ver, im.ver);
            if (!ok) fail(j, L"Ubiquiti %hs is in bank %d, but the ONU will start it at its next restart: the choice could not be set back.", im.ver, j->target);
            else swprintf(j->msg, 1000, L"Ubiquiti %hs is in bank %d, written and checked. The ONU still runs bank %d.\nTo use it, click Boot this bank next to bank %d.%s%s", im.ver, j->target, j->run, j->target, j->folder[0] ? L"\nBackup: " : L"", j->folder);
        }
    }
    imgFree(&im);
}

// ---------- start the firmware in the other bank ----------
static void locoStartBank(Job* j) {
    Bank* b = &j->bank[j->target];
    Image im = { 0 };
    Res r = { 0 };
    char v[300];
    int t = j->target;
    if (t == j->run) { fail(j, L"Bank %d is already running.", t); return; }
    if (b->kind == K_EMPTY) { fail(j, L"Bank %d holds no firmware. Nothing was changed.", t); return; }
    if (!(j->trial && b->kind == K_STOCK) && !locoIsSettled(j)) return;     // away from a LocoOS on trial is always allowed
    if (!locoReadBank(j, t, 10, 60, &im)) return;                    // a bank that does not check out is never started
    char ver[64];
    strcpy(ver, im.ver);
    imgFree(&im);
    say(j, 70, L"Choosing the bank…");
    BOOL ok = ssh(j, L"" LOCO_TOOL " switch", NULL, 0, 40000, &r), once = FALSE;
    if (ok && !outVal(r.out, "ok", v, sizeof v)) ok = fail(j, L"Not switched: %.200hs", r.out[0] ? r.out : "the ONU gave no answer");
    else once = !strcmp(v, "once");
    resFree(&r);
    if (!ok) return;
    if (once) { locoRestartReef(j, ver); return; }
    say(j, 85, L"Restarting the ONU…");
    int kind = b->kind;
    ok = locoRestart(j);
    j->known = FALSE;
    if (!ok) fail(j, L"Bank %d is chosen, but the ONU did not take the restart. Unplug its power for 10 seconds.", t);
    else swprintf(j->msg, 1000, L"The ONU is restarting into %s %hs in bank %d. It's back in about two minutes.", kindName(D_LOCO, kind), ver, t);
}

static void locoRunJob(Job* j) {
    if (locoCheck(j)) {
        if (j->op == OP_CHECK) {
            wchar_t a[160], b[160];
            bankText(j, 0, a, 160); bankText(j, 1, b, 160);
            swprintf(j->msg, 1000, L"%s\n%s\n%s", a, b, j->settled ? L"To switch, click Boot this bank. To install an image, choose the file and click Flash."
                : j->trial ? L"The running firmware is on trial: it stays once the fiber is up and it was reached." : L"The ONU is about to start its other bank. Restart it before you flash.");
        }
        else if (j->op == OP_SAVE) locoSaveBank(j);
        else if (j->op == OP_START) locoStartBank(j);
        else locoFlash(j);
    }
}
