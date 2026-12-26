// Talking to the ONU: Windows' own OpenSSH client (System32\OpenSSH\ssh.exe).
// The password never goes on a command line or to disk: ssh asks for it through SSH_ASKPASS, which points
// at this exe, and this exe (started with ONUFLASH_ASKPASS=1) prints it from an environment variable.
//
// Two ONUs, each with a file of its own for all that is read and written on it: wave.c and loco.c. The ONU says which
// one it is before anything else happens (findOnu), and its own file then checks it once more in its own way.
// An image names its ONU too, and is only ever written to that one.

#include <bcrypt.h>
#include <winhttp.h>

enum { OP_CHECK, OP_SAVE, OP_START, OP_FLASH };
enum { K_EMPTY, K_REEF, K_STOCK };                               // what a bank or an image holds; REEF: WaveOS or LocoOS
enum { D_NONE, D_WAVE, D_LOCO };                                 // which ONU
#define WAVE_NPARTS 13
#define MTD_MAX (64 * 1024 * 1024)

typedef struct { int kind; BOOL cut; char ver[64]; } Bank;       // cut: a write did not finish

typedef struct {
    int op, port, webPort, target;                               // target: the bank to save, flash or start
    wchar_t file[MAX_PATH];
    wchar_t host[128], user[64], pw[128];
    BOOL forgetKey, noOpen, noBackup;                            // noBackup: flash without the full backup first
    BOOL keep;                                                   // Wave Fiber, in: WaveOS was just started on trial; out: it waits for its password
    // results
    BOOL err, keyChanged, talked, gone;                          // talked: the ONU took a command; gone: WaveOS went back before it was kept
    wchar_t msg[1000], folder[MAX_PATH];
    // what the ONU said
    int dev;                                                     // which ONU it is
    BOOL known, settled, trial;                                  // settled: the running bank is the one the boot loader starts
    int run;
    Bank bank[2];
    // the Wave Fiber's
    BOOL reef, unsignedImg;                                      // reef: WaveOS runs
    int memKB, mtd[WAVE_NPARTS];
    char sn[32];
    // the Loco's
    char base[2][64];                                            // Ubiquiti's version under each bank's firmware
    char spi[16];                                                // the small chip's part with this ONU's own data: "sec", or on 3.x all of it, "spi_flash"
} Job;

static void say(Job* j, int percent, const wchar_t* text);      // progress (main.c)

static void sayWait(Job* j, int percent, const wchar_t* os, ULONGLONG from);     // the same while an OS starts, with the seconds
static BOOL fail(Job* j, const wchar_t* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vswprintf(j->msg, 1000, fmt, a);
    va_end(a);
    j->err = TRUE;
    return FALSE;
}

static void appDir(wchar_t* out, int cch) {
    wchar_t base[MAX_PATH];
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH)) wcscpy(base, L".");
    swprintf(out, cch, L"%s\\ONU Flasher", base);
    CreateDirectoryW(out, NULL);
}
// 8.3 form (ssh splits SSH_ASKPASS and option values at spaces)
static void shortOf(const wchar_t* path, wchar_t* out, int cch) {
    if (!GetShortPathNameW(path, out, cch)) lstrcpynW(out, path, cch);
}

// ---------- running ssh ----------
static Job* g_writing;                                           // while the ONU writes a bank: its lines "writing N OF" are the progress
typedef struct { HANDLE h; BYTE* buf; size_t len, cap, max; BOOL out; } Reader;
static DWORD WINAPI readerThread(LPVOID p) {
    Reader* r = (Reader*)p;
    BYTE tmp[32768];
    DWORD got;
    while (ReadFile(r->h, tmp, sizeof tmp, &got, NULL) && got) {
        if (r->len + got > r->max) continue;                    // more than asked for: drained, and seen as wrong by len
        if (r->len + got + 1 > r->cap) {
            size_t c = max(r->cap + r->cap / 2, r->len + got + 65536);
            BYTE* n = (BYTE*)realloc(r->buf, c);
            if (!n) continue;
            r->buf = n; r->cap = c;
        }
        memcpy(r->buf + r->len, tmp, got);
        r->len += got;
        r->buf[r->len] = 0;
        if (g_writing && r->out) {
            int n, of;
            char* last = NULL;
            for (char* c = (char*)r->buf; (c = strstr(c, "writing ")); c++) last = c;
            if (last && strchr(last, '\n') && sscanf(last, "writing %d %d", &n, &of) == 2 && of > 0)
                say(g_writing, 60 + 24 * n / of, L"Writing and checking the other bank. Don't unplug the ONU…");
        }
    }
    return 0;
}
typedef struct { HANDLE h; const BYTE* p; size_t n; } Writer;
static DWORD WINAPI writerThread(LPVOID p) {
    Writer* w = (Writer*)p;
    while (w->n) {
        DWORD did = 0;
        if (!WriteFile(w->h, w->p, (DWORD)min(w->n, (size_t)32768), &did, NULL) || !did) break;
        w->p += did; w->n -= did;
    }
    CloseHandle(w->h);
    return 0;
}

typedef struct { int code; char* out; size_t len; char err[2048]; } Res;    // out: always 0-ended, free() it
static void resFree(Res* r) { free(r->out); memset(r, 0, sizeof *r); }

// code: the exit code, -1 could not start, -2 timed out
static Res runProc(wchar_t* cmd, const void* in, size_t inLen, DWORD timeoutMs) {
    Res res = { -1, NULL, 0, "" };
    res.out = (char*)calloc(1, 1);
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE inR = NULL, inW = NULL, outR = NULL, outW = NULL, erR = NULL, erW = NULL;
    if (!CreatePipe(&inR, &inW, &sa, 0) || !CreatePipe(&outR, &outW, &sa, 1 << 18) || !CreatePipe(&erR, &erW, &sa, 0)) return res;
    SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(erR, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = { sizeof si };
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = inR; si.hStdOutput = outW; si.hStdError = erW;
    PROCESS_INFORMATION pi;
    BOOL ok = CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(inR); CloseHandle(outW); CloseHandle(erW);
    if (!ok) { CloseHandle(inW); CloseHandle(outR); CloseHandle(erR); return res; }
    Reader ro = { outR, NULL, 0, 0, MTD_MAX + (1 << 20), TRUE }, re = { erR, NULL, 0, 0, 65536 };
    Writer w = { inW, (const BYTE*)in, inLen };
    HANDLE t[3] = { CreateThread(NULL, 0, readerThread, &ro, 0, NULL), CreateThread(NULL, 0, readerThread, &re, 0, NULL),
                    CreateThread(NULL, 0, writerThread, &w, 0, NULL) };
    DWORD code = 0;
    if (WaitForSingleObject(pi.hProcess, timeoutMs) == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 3000);
        res.code = -2;
    } else { GetExitCodeProcess(pi.hProcess, &code); res.code = code == (DWORD)-1 || code == (DWORD)-2 ? 255 : (int)code; }
    for (int i = 0; i < 3; i++) { WaitForSingleObject(t[i], INFINITE); CloseHandle(t[i]); }   // the pipes' other ends are closed
    CloseHandle(outR); CloseHandle(erR);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    if (ro.buf) { free(res.out); res.out = (char*)ro.buf; res.len = ro.len; }
    if (re.buf) { lstrcpynA(res.err, (char*)re.buf, sizeof res.err); free(re.buf); }
    return res;
}

static void bareHost(const Job* j, wchar_t* host, int cch) {
    lstrcpynW(host, j->host, cch);
    if (host[0] == L'[') { wchar_t* e = wcschr(host, L']'); if (e) *e = 0; memmove(host, host + 1, wcslen(host) * sizeof(wchar_t)); }
}

// Runs remote (no quotes in it) with in as its input. FALSE, with the message set, when ssh itself failed.
static BOOL sshOnce(Job* j, const wchar_t* remote, const void* in, size_t inLen, DWORD timeoutMs, Res* res) {
    wchar_t sys[MAX_PATH], exeSsh[MAX_PATH], dir[MAX_PATH], kh[MAX_PATH], khs[MAX_PATH], exe[MAX_PATH], exes[MAX_PATH], host[128];
    memset(res, 0, sizeof *res);
    GetSystemDirectoryW(sys, MAX_PATH);
    swprintf(exeSsh, MAX_PATH, L"%s\\OpenSSH\\ssh.exe", sys);
    if (GetFileAttributesW(exeSsh) == INVALID_FILE_ATTRIBUTES)
        return fail(j, L"Windows' OpenSSH client is not installed. Add it in Settings › System › Optional features › OpenSSH Client.");
    appDir(dir, MAX_PATH);
    swprintf(kh, MAX_PATH, L"%s\\known_hosts", dir);
    HANDLE f = CreateFileW(kh, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS, 0, NULL);   // must exist for its short name
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    shortOf(kh, khs, MAX_PATH);
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    shortOf(exe, exes, MAX_PATH);
    bareHost(j, host, 128);
    wchar_t cmd[3000];
    if (j->forgetKey) {
        j->forgetKey = FALSE;
        if (j->port == 22) swprintf(cmd, 3000, L"\"%s\\OpenSSH\\ssh-keygen.exe\" -R \"%s\" -f \"%s\"", sys, host, kh);
        else swprintf(cmd, 3000, L"\"%s\\OpenSSH\\ssh-keygen.exe\" -R \"[%s]:%d\" -f \"%s\"", sys, host, j->port, kh);
        Res k = runProc(cmd, NULL, 0, 10000);
        resFree(&k);
    }
    // the last two lines: older Ubiquiti firmware only offers these
    swprintf(cmd, 3000, L"\"%s\" -T -p %d -o ConnectTimeout=12 -o ServerAliveInterval=10 -o ServerAliveCountMax=6 "
             L"-o StrictHostKeyChecking=accept-new -o UserKnownHostsFile=%s -o GlobalKnownHostsFile=NUL "
             L"-o PreferredAuthentications=password,keyboard-interactive -o PubkeyAuthentication=no "
             L"-o NumberOfPasswordPrompts=1 -o LogLevel=ERROR "
             L"-o HostKeyAlgorithms=+ssh-rsa -o KexAlgorithms=+diffie-hellman-group14-sha1 "
             L"-l \"%s\" \"%s\" \"%s\"", exeSsh, j->port, khs, j->user, host, remote);
    SetEnvironmentVariableW(L"SSH_ASKPASS", exes);
    SetEnvironmentVariableW(L"SSH_ASKPASS_REQUIRE", L"force");
    SetEnvironmentVariableW(L"DISPLAY", L"localhost:0");
    SetEnvironmentVariableW(L"ONUFLASH_ASKPASS", L"1");
    SetEnvironmentVariableW(L"ONUFLASH_PW", j->pw);
    *res = runProc(cmd, in, inLen, timeoutMs);
    SetEnvironmentVariableW(L"ONUFLASH_PW", NULL);
    SetEnvironmentVariableW(L"ONUFLASH_ASKPASS", NULL);
    SetEnvironmentVariableW(L"SSH_ASKPASS", NULL);
    SetEnvironmentVariableW(L"SSH_ASKPASS_REQUIRE", NULL);
    SetEnvironmentVariableW(L"DISPLAY", NULL);

    const char* e = res->err;
    if (res->code == -1) return fail(j, L"Couldn't start Windows' SSH client.");
    if (res->code == -2) return fail(j, L"%s stopped answering.", host);
    if (res->code != 255) return j->talked = TRUE;                           // the remote command's own code
    if (strstr(e, "IDENTIFICATION HAS CHANGED") || strstr(e, "Host key verification failed")) {
        j->keyChanged = TRUE;
        return fail(j, L"%s has a different SSH key than last time. That is normal for another ONU, or after new firmware.", host);
    }
    if (strstr(e, "Permission denied") && j->keep) return fail(j, L"WaveOS refused that password. If you haven't set your own yet: open https://%s and set one (original ReefOS: sign in there as root / admin first). Then type it here and click Keep WaveOS.", host);
    if (strstr(e, "Permission denied")) return fail(j, L"The ONU refused the username or password.\nUbiquiti firmware: usually ubnt / ubnt. WaveOS and LocoOS: admin (original ReefOS: root), with the password you set on the web page. They take none here until you have set one.");
    if (strstr(e, "refused")) return fail(j, L"%s does not accept SSH. Turn SSH on in the ONU's settings.", host);
    if (strstr(e, "timed out") || strstr(e, "No route") || strstr(e, "unreachable") || strstr(e, "resolve"))
        return fail(j, L"Couldn't reach %s. Check the address and the cable.", host);
    return fail(j, L"The connection to %s was lost. %.200hs", host, e);
}
// Each firmware has its own login: what was typed is tried first, then the other name of WaveOS (admin here, root in the original
// ReefOS), then Ubiquiti's own default, so that a start of the other bank needs no other login. A refused login ran nothing.
static BOOL ssh(Job* j, const wchar_t* remote, const void* in, size_t inLen, DWORD timeoutMs, Res* res) {
    wchar_t user[64], pw[128], msg[1000];
    if (sshOnce(j, remote, in, inLen, timeoutMs, res)) return TRUE;
    wcscpy(user, j->user); wcscpy(pw, j->pw); wcscpy(msg, j->msg);
    BOOL admin = !wcscmp(user, L"admin"), root = !wcscmp(user, L"root"), ok = FALSE;
    for (int i = 0; i < 2 && !ok; i++) {
        if (res->code != 255 || !strstr(res->err, "Permission denied")) break;
        if (i == 0 ? j->dev == D_LOCO || (!admin && !root) : j->keep || (!wcscmp(user, L"ubnt") && !wcscmp(pw, L"ubnt"))) continue;
        resFree(res);
        wcscpy(j->user, i ? L"ubnt" : admin ? L"root" : L"admin");
        if (i) wcscpy(j->pw, L"ubnt");
        j->err = FALSE; j->msg[0] = 0;
        ok = sshOnce(j, remote, in, inLen, timeoutMs, res);
    }
    if (!ok && res->code == 255 && strstr(res->err, "Permission denied")) { wcscpy(j->user, user); wcscpy(j->pw, pw); wcscpy(j->msg, msg); }
    SecureZeroMemory(pw, sizeof pw);
    return ok;
}
static BOOL script(Job* j, const char* text, DWORD timeoutMs, Res* res) { return ssh(j, L"sh", text, strlen(text), timeoutMs, res); }

// The value after "KEY " on its own line of the output, or "" (FALSE when the line is missing).
static BOOL outVal(const char* out, const char* key, char* val, int cch) {
    size_t kl = strlen(key);
    val[0] = 0;
    for (const char* p = out; p && *p; ) {
        const char* e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len >= kl && !strncmp(p, key, kl) && (len == kl || p[kl] == ' ')) {
            size_t s = len > kl ? kl + 1 : kl, n = min(len - s, (size_t)cch - 1);
            memcpy(val, p + s, n); val[n] = 0;
            while (n && (val[n - 1] == '\r' || val[n - 1] == ' ')) val[--n] = 0;
            return TRUE;
        }
        p = e ? e + 1 : NULL;
    }
    return FALSE;
}

static BOOL hashHex(LPCWSTR alg, const void* p, size_t n, char* hex) {
    BCRYPT_ALG_HANDLE a = NULL;
    BYTE h[32];
    DWORD len = !wcscmp(alg, BCRYPT_MD5_ALGORITHM) ? 16 : 32;
    if (BCryptOpenAlgorithmProvider(&a, alg, NULL, 0)) return FALSE;
    LONG st = BCryptHash(a, NULL, 0, (PUCHAR)p, (ULONG)n, h, len);
    BCryptCloseAlgorithmProvider(a, 0);
    if (st) return FALSE;
    for (DWORD i = 0; i < len; i++) sprintf(hex + 2 * i, "%02x", h[i]);
    return TRUE;
}

static unsigned rd32(const BYTE* p) { return (unsigned)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void wr32(BYTE* p, unsigned v) { p[0] = (BYTE)(v >> 24); p[1] = (BYTE)(v >> 16); p[2] = (BYTE)(v >> 8); p[3] = (BYTE)v; }
static unsigned crcRun(unsigned c, const BYTE* p, size_t n) {
    static unsigned t[256];
    if (!t[1]) for (unsigned i = 0; i < 256; i++) { unsigned v = i; for (int k = 0; k < 8; k++) v = v & 1 ? v >> 1 ^ 0xEDB88320u : v >> 1; t[i] = v; }
    while (n--) c = c >> 8 ^ t[(c ^ *p++) & 255];
    return c;
}
static unsigned crcOf(const BYTE* p, size_t n) { return ~crcRun(0xFFFFFFFFu, p, n); }
static unsigned crcUbi(const BYTE* p, size_t n) { return crcRun(0xFFFFFFFFu, p, n); }


// ---------- what both have ----------
typedef struct { BYTE* p; size_t n; unsigned kn, rn; int dev, kind; char ver[64]; } Image;   // kn, rn: the Wave Fiber's kernel and rootfs
static void imgFree(Image* im) { free(im->p); memset(im, 0, sizeof *im); }
static const wchar_t* devName(int dev) { return dev == D_WAVE ? L"Wave Fiber" : L"UFiber Loco"; }
static const wchar_t* osName(int dev) { return dev == D_WAVE ? L"WaveOS" : L"LocoOS"; }
static const wchar_t* kindName(int dev, int kind) { return kind == K_REEF ? osName(dev) : kind == K_STOCK ? L"Ubiquiti" : L"Empty"; }

static void plain(char* out, int cch, const char* in) {          // goes into a file name: plain characters only
    int n = 0;
    for (; *in && n < cch - 1; in++)
        if ((*in >= '0' && *in <= '9') || (*in >= 'A' && *in <= 'Z') || (*in >= 'a' && *in <= 'z') || strchr("._+-", *in)) out[n++] = *in;
    out[n] = 0;
}
static BOOL saveFile(const wchar_t* path, const void* p, size_t n) {
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    DWORD w = 0;
    BOOL ok = WriteFile(f, p, (DWORD)n, &w, NULL) && w == n && FlushFileBuffers(f);
    return CloseHandle(f) && ok;
}
// Backups go next to this exe.
static BOOL backupDir(Job* j, wchar_t* out) {                    // MAX_PATH
    if (!GetEnvironmentVariableW(L"ONUFLASH_BACKUPS", out, MAX_PATH)) {     // the tests
        DWORD n = GetModuleFileNameW(NULL, out, MAX_PATH);
        wchar_t* e = n && n < MAX_PATH ? wcsrchr(out, L'\\') : NULL;
        if (!e) return fail(j, L"Couldn't find this app's folder. Nothing was changed on the ONU.");
        *e = 0;
    }
    wchar_t t[MAX_PATH + 24];                                    // before a long read: can files be made here?
    swprintf(t, MAX_PATH + 24, L"%s\\~onf-%lu.tmp", out, GetCurrentProcessId());
    HANDLE f = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (f == INVALID_HANDLE_VALUE) return fail(j, L"Backups go next to this app, but files can't be saved in %s. Move the app to another folder. Nothing was changed on the ONU.", out);
    CloseHandle(f);
    return TRUE;
}
static void stamp(wchar_t* out, int cch) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    swprintf(out, cch, L"%04d-%02d-%02d %02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
}

// a bank's firmware as a file that names its ONU
static BOOL saveImage(const wchar_t* dir, int bank, const Image* im, wchar_t* path) {
    wchar_t t[40];
    stamp(t, 40);
    swprintf(path, MAX_PATH, L"%s\\%s, %s %hs, bank %d, %s.bin", dir, devName(im->dev), kindName(im->dev, im->kind), im->ver, bank, t);
    return saveFile(path, im->p, im->n);
}
// WaveOS and LocoOS answer GET /api/health on port 80 with "ok":true; the Ubiquiti firmware does not.
static BOOL reefHealth(const Job* j, char* trial) {              // trial, 16: how its trial stands, empty before WaveOS v0.4
    wchar_t host[128];
    bareHost(j, host, 128);
    BOOL yes = FALSE;
    HINTERNET s = WinHttpOpen(L"Mozilla/5.0", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    if (s) WinHttpSetTimeouts(s, 3000, 3000, 3000, 3000);
    HINTERNET c = s ? WinHttpConnect(s, host, (INTERNET_PORT)j->webPort, 0) : NULL;
    HINTERNET q = c ? WinHttpOpenRequest(c, L"GET", L"/api/health", NULL, NULL, NULL, 0) : NULL;
    DWORD off = WINHTTP_DISABLE_REDIRECTS, got = 0;
    if (q) WinHttpSetOption(q, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off);
    char b[512];
    if (q && WinHttpSendRequest(q, NULL, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(q, NULL) && WinHttpReadData(q, b, sizeof b - 1, &got)) {
        b[got] = 0;
        yes = strstr(b, "\"ok\":true") != NULL;
        const char* t = strstr(b, "\"trial\":\"");
        if (trial && t) sscanf(t + 9, "%15[a-z]", trial);
    }
    if (q) WinHttpCloseHandle(q);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return yes;
}
static BOOL reefAnswers(const Job* j) { return reefHealth(j, NULL); }

static void bankText(const Job* j, int b, wchar_t* out, int cch) {
    const Bank* k = &j->bank[b];
    swprintf(out, cch, L"Bank %d: %s%s%hs%s", b, kindName(j->dev, k->kind), k->kind ? L" " : L"", k->kind ? k->ver : "", b == j->run ? L" (running)" : k->cut ? L" (incomplete)" : L"");
}

static const wchar_t* imgLoad(const wchar_t* path, Image* im);  // below
#include "wave.c"
#include "loco.c"

// NULL when the file is a whole image for one of the two ONUs, im->dev; else what is wrong with it
static const wchar_t* imgLoad(const wchar_t* path, Image* im) {
    static const wchar_t none[] = L"This isn't a firmware image for the Wave Fiber or the UFiber Loco. For WaveOS or LocoOS, choose the .bin file from its download. From a full backup, choose a file with \"bank\" in its name.";
    memset(im, 0, sizeof *im);
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return L"The image file can't be opened.";
    LARGE_INTEGER z;
    const wchar_t* why = NULL;
    DWORD got = 0;
    if (!GetFileSizeEx(f, &z) || z.QuadPart < 4 || z.QuadPart > LOCO_IMG_MAX) why = none;
    else if (!(im->p = (BYTE*)malloc((size_t)z.QuadPart)) || !ReadFile(f, im->p, (DWORD)z.QuadPart, &got, NULL) || got != z.QuadPart) why = L"The image file can't be read.";
    CloseHandle(f);
    im->n = got;
    if (!why) why = !memcmp(im->p, "UBNT", 4) ? locoImgCheck(im) : !memcmp(im->p, "ONUF", 4) || !memcmp(im->p, "hsqs", 4) || rd32(im->p) == 0x27051956u ? waveImgCheck(im) : none;
    if (why) imgFree(im);
    return why;
}

// ---------- which ONU is it ----------
static BOOL findOnu(Job* j) {                                    // only looks
    Res r;
    char v[16], d[8];
    BOOL ok = ssh(j, L"if [ -e /etc/UBNTUF_LOCO ]; then echo ONU loco; elif [ -e /etc/onu-update.keys ] || [ -e /proc/ubnthal/sn ]; then echo ONU wave; else echo ONU other; fi; echo DONE; exit 0", NULL, 0, 40000, &r);
    if (ok) {
        outVal(r.out, "ONU", v, sizeof v);
        j->dev = !strcmp(v, "wave") ? D_WAVE : !strcmp(v, "loco") ? D_LOCO : D_NONE;
        if (!outVal(r.out, "DONE", d, sizeof d)) ok = fail(j, L"The ONU's answer was cut short. Try again. Nothing was changed.");
        else if (!j->dev) ok = fail(j, L"This isn't a UFiber Loco or a Wave Fiber. Nothing was changed.");
    }
    resFree(&r);
    return ok;
}
static BOOL fits(Job* j) {                                       // the image is this ONU's
    Image im;
    const wchar_t* why = imgLoad(j->file, &im);
    int dev = im.dev;
    imgFree(&im);
    if (why) return fail(j, L"%s Nothing was changed on the ONU.", why);
    if (dev != j->dev) return fail(j, L"This file is for the %s, but this ONU is a %s. Choose a file for the %s. Nothing was changed on the ONU.", devName(dev), devName(j->dev), devName(j->dev));
    return TRUE;
}
static void runJob(Job* j) {
    say(j, 2, L"Checking the ONU…");
    if (j->keep) j->dev = D_WAVE;                                // WaveOS on trial, started by this app just now
    if ((j->keep || findOnu(j)) && (j->op != OP_FLASH || fits(j))) {
        if (j->dev == D_WAVE) waveRunJob(j); else locoRunJob(j);
    }
    SecureZeroMemory(j->pw, sizeof j->pw);
}

// Askpass mode: print the password for ssh, then quit.
static int askpassMain(void) {
    wchar_t pw[128] = L"";
    GetEnvironmentVariableW(L"ONUFLASH_PW", pw, 128);
    char u[512];
    int n = WideCharToMultiByte(CP_UTF8, 0, pw, -1, u, sizeof u - 2, NULL, NULL);
    if (n < 1) n = 1;
    u[n - 1] = '\n'; u[n] = 0;
    DWORD w;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), u, (DWORD)n, &w, NULL);
    SecureZeroMemory(pw, sizeof pw);
    SecureZeroMemory(u, sizeof u);
    return 0;
}
