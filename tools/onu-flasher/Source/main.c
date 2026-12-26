// ONU Flasher - puts a firmware image, such as WaveOS or LocoOS, on a Ubiquiti Wave Fiber or UFiber Loco
// over SSH; it finds out which of the two it is, shows what is in its two banks, saves and starts them (onu.c).
//
// Command line:
//   --dark / --light       force a theme
//   --snap=<folder>        save pictures of the window in both themes and quit [--text=<status>] [--busy]
//   --run=check|save|start|flash --host=<ip> --user=<name> [--bank=0|1] [--file=<image>] [--port=22] [--web=80] [--trust] [--keep] [--no-backup] [--out=<file>]
//                          the same without the window (password from ONUFLASH_PW)
// (started by ssh with ONUFLASH_ASKPASS=1 it only prints the password)

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#include <uxtheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <wchar.h>
#include <wctype.h>
#include <d2d1.h>     // must follow the shell headers: it redefines a macro they depend on
#include <dwrite.h>
#include "version.h"

#ifndef min
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#endif
#ifndef WM_DWMCOLORIZATIONCOLORCHANGED
#define WM_DWMCOLORIZATIONCOLORCHANGED 0x0320
#endif

#define APP_NAME L"ONU Flasher"
#define REG_KEY L"Software\\ONU Flasher"

static int g_dpi = 96;
static BOOL g_forceTheme;
static int dp(double dip) { return (int)lround(dip * g_dpi / 96.0); }

#include "gfx.c"
#include "onu.c"

// ---------- state ----------
enum { W_NONE = 0, W_F0, W_F1, W_F2, W_SAVE0, W_SAVE1, W_BOOT0, W_BOOT1, W_BROWSE, W_CHECK, W_FLASH, W_BACKUP, W_ACCEPT, W_REJECT, W_COUNT };
enum { F_HOST, F_USER, F_PW, NF };
static const wchar_t* const g_label[NF] = { L"ONU address", L"SSH username", L"SSH password" };
static const wchar_t* const g_hint[NF] = { L"", L"ubnt or admin", L"Password" };

typedef struct { wchar_t buf[128]; int len, caret, anchor; } Field;   // selected: between anchor and caret

static RECT g_rc[W_COUNT];
static HWND g_hwnd;
static int g_hot, g_press, g_arm, g_percent, g_focus = F_HOST, g_drag = -1;
static BOOL g_active = TRUE, g_busy, g_caretOn = TRUE, g_err, g_keyChanged;
static Field g_f[NF];
static wchar_t g_status[1000];
static int g_statusTop, g_statusBottom;
static Font g_fTitle;
// from the last check; forgotten when the address changes or the ONU restarts
static BOOL g_known;
static BOOL g_ask;                                               // the dialog about a changed SSH key is open
static int g_askOp, g_askBank;                                   // what goes on when it is accepted
static RECT g_dlg;
static BOOL g_keep;                                              // WaveOS runs on trial and waits for its password: Check is Keep WaveOS
static Field g_oldUser;                                          // the username before that
static int g_run, g_dev;                                          // g_dev: which ONU, once known
static RECT g_bankRc[2];
static Bank g_bank[2];
// the image file
static wchar_t g_file[MAX_PATH], g_fileText[200];
static int g_fileKind, g_fileDev;
static RECT g_fileRc;
static BOOL g_backup = TRUE;                                      // back up the whole ONU before flashing

#define CW 500
#define CH 672
#define TIMER_ANIM 1
#define TIMER_CARET 2
#define TIMER_ARM 3
#define TIMER_WAIT 4
#define WM_APP_DONE (WM_APP + 1)
#define WM_APP_STEP (WM_APP + 2)
#define WM_APP_WAIT (WM_APP + 3)

static void redraw(void) { if (g_hwnd) InvalidateRect(g_hwnd, NULL, FALSE); }
static BOOL isField(int id) { return id >= W_F0 && id < W_F0 + NF; }

static int textWidth(const Font* f, const wchar_t* s) {
    if (!g_dw || !f->dw || !s || !*s) return 0;
    IDWriteTextLayout* l = NULL;
    int w = 0;
    if (SUCCEEDED(g_dw->lpVtbl->CreateTextLayout(g_dw, s, (UINT32)wcslen(s), f->dw, 4000.0f, 200.0f, &l))) {
        DWRITE_TEXT_METRICS m;
        if (SUCCEEDED(l->lpVtbl->GetMetrics(l, &m))) w = (int)ceil(m.widthIncludingTrailingWhitespace);
        comRelease(l);
    }
    return w;
}

// ---------- settings (no password: it is never stored) ----------
static void loadPrefs(void) {
    wchar_t s[128]; DWORD cb;
    cb = sizeof s; if (RegGetValueW(HKEY_CURRENT_USER, REG_KEY, L"User", RRF_RT_REG_SZ, NULL, s, &cb) == ERROR_SUCCESS) { wcscpy(g_f[F_USER].buf, s); }
    else wcscpy(g_f[F_USER].buf, L"ubnt");
    DWORD d; cb = sizeof d;
    if (RegGetValueW(HKEY_CURRENT_USER, REG_KEY, L"Backup", RRF_RT_REG_DWORD, NULL, &d, &cb) == ERROR_SUCCESS) g_backup = d != 0;
    for (int i = 0; i < NF; i++) g_f[i].len = g_f[i].caret = g_f[i].anchor = (int)wcslen(g_f[i].buf);
}
static void savePrefs(void) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) != ERROR_SUCCESS) return;
    RegDeleteValueW(k, L"Host");                                 // older versions kept the last address; it always starts blank
    RegSetValueExW(k, L"User", 0, REG_SZ, (const BYTE*)g_f[F_USER].buf, (DWORD)(wcslen(g_f[F_USER].buf) + 1) * sizeof(wchar_t));
    DWORD d = g_backup;
    RegSetValueExW(k, L"Backup", 0, REG_DWORD, (const BYTE*)&d, sizeof d);
    RegCloseKey(k);
}

static void defaultStatus(void) {
    g_err = FALSE;
    wcscpy(g_status, g_known ? L"Boot this bank restarts the ONU into that bank's firmware. Back up copies it to a file next to this app.\nFlash writes the image file to the bank that isn't running."
        : L"Click Check to see what is in the ONU's two firmware banks.\nFlash never touches the running bank.");
}

// ---------- text boxes ----------
static BOOL fieldChar(int fi, wchar_t c) { return fi == F_PW ? c >= L' ' : c > L' ' && c < 0x7F; }
static void selOf(const Field* f, int* a, int* b) { *a = min(f->caret, f->anchor); *b = max(f->caret, f->anchor); }
static void fieldSelAll(int fi) { g_f[fi].anchor = 0; g_f[fi].caret = g_f[fi].len; }
static BOOL fieldDelSel(Field* f) {
    int a, b;
    selOf(f, &a, &b);
    if (a == b) return FALSE;
    memmove(f->buf + a, f->buf + b, (f->len - b + 1) * sizeof(wchar_t));
    f->len -= b - a;
    f->caret = f->anchor = a;
    return TRUE;
}
static void fieldInsert(int fi, const wchar_t* s) {
    Field* f = &g_f[fi];
    fieldDelSel(f);
    for (; *s; s++) {
        if (!fieldChar(fi, *s) || f->len >= 126) continue;
        memmove(f->buf + f->caret + 1, f->buf + f->caret, (f->len - f->caret + 1) * sizeof(wchar_t));
        f->buf[f->caret++] = *s;
        f->len++;
    }
    f->anchor = f->caret;
}
static void fieldPaste(int fi) {
    if (!OpenClipboard(g_hwnd)) return;
    HANDLE m = GetClipboardData(CF_UNICODETEXT);
    const wchar_t* t = m ? (const wchar_t*)GlobalLock(m) : NULL;
    if (t) {
        wchar_t s[128];
        lstrcpynW(s, t, 128);
        GlobalUnlock(m);
        wchar_t* p = s; while (*p == L' ' || *p == L'\t') p++;
        size_t n = wcslen(p); while (n && (p[n - 1] == L' ' || p[n - 1] == L'\r' || p[n - 1] == L'\n' || p[n - 1] == L'\t')) p[--n] = 0;
        fieldInsert(fi, p);
    }
    CloseClipboard();
}
static void fieldCopy(int fi) {
    if (fi == F_PW) return;                                     // as Windows: a password box does not copy
    const Field* f = &g_f[fi];
    int a, b;
    selOf(f, &a, &b);
    if (a == b) { a = 0; b = f->len; }
    if (a == b || !OpenClipboard(g_hwnd)) return;
    HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, (b - a + 1) * sizeof(wchar_t));
    if (m) {
        wchar_t* d = (wchar_t*)GlobalLock(m);
        memcpy(d, f->buf + a, (b - a) * sizeof(wchar_t));
        d[b - a] = 0;
        GlobalUnlock(m);
        EmptyClipboard();
        if (!SetClipboardData(CF_UNICODETEXT, m)) GlobalFree(m);
    }
    CloseClipboard();
}
// what a box shows: the password as dots
static void shown(int fi, int from, int to, wchar_t* out) {
    int n = 0;
    for (int k = from; k < to && n < 127; k++) out[n++] = fi == F_PW ? L'\x25CF' : g_f[fi].buf[k];
    out[n] = 0;
}
static int fieldStart(int fi) {
    const Field* f = &g_f[fi];
    RECT b = g_rc[W_F0 + fi];
    int room = b.right - b.left - dp(22), start = 0;
    wchar_t s[128];
    for (;;) {
        shown(fi, start, f->caret, s);
        if (start >= f->caret || textWidth(&g_fBody, s) <= room) return start;
        start++;
    }
}
static int fieldHit(int fi, int x) {
    const Field* f = &g_f[fi];
    int start = fieldStart(fi), x0 = g_rc[W_F0 + fi].left + dp(11), best = f->len, bestD = 1 << 30;
    wchar_t s[128];
    for (int k = start; k <= f->len; k++) {
        shown(fi, start, k, s);
        int d = abs(x0 + textWidth(&g_fBody, s) - x);
        if (d < bestD) { bestD = d; best = k; }
    }
    return best;
}

// ---------- layout ----------
#define BACKUP_TEXT L"Back up the whole ONU before flashing"
static void layout(void) {
    int x0 = dp(20), x1 = dp(CW - 20), mid = dp(CW / 2), g = dp(6), y = dp(20);
    SetRect(&g_rc[W_F0 + F_HOST], x0, y + dp(24), x1 - dp(96 + 8), y + dp(24 + 32));
    SetRect(&g_rc[W_CHECK], x1 - dp(96), y + dp(24), x1, y + dp(24 + 32));
    y += dp(24 + 32 + 12);
    SetRect(&g_rc[W_F0 + F_USER], x0, y + dp(24), mid - g, y + dp(24 + 32));
    SetRect(&g_rc[W_F0 + F_PW], mid + g, y + dp(24), x1, y + dp(24 + 32));
    y += dp(24 + 32 + 12);
    for (int b = 0; b < 2; b++) {
        int t = y + dp(24 + b * 68);
        SetRect(&g_bankRc[b], x0, t, x1, t + dp(62));
        SetRect(&g_rc[W_BOOT0 + b], x1 - dp(14 + 126), t + dp(15), x1 - dp(14), t + dp(15 + 32));
        SetRect(&g_rc[W_SAVE0 + b], x1 - dp(14 + 126 + 8 + 78), t + dp(15), x1 - dp(14 + 126 + 8), t + dp(15 + 32));
    }
    y += dp(24 + 68 + 62 + 12);
    SetRect(&g_fileRc, x0, y + dp(24), x1 - dp(96 + 8), y + dp(24 + 32));
    SetRect(&g_rc[W_BROWSE], x1 - dp(96), y + dp(24), x1, y + dp(24 + 32));
    y += dp(24 + 32 + 8);
    SetRect(&g_rc[W_BACKUP], x0, y, x0 + dp(28) + textWidth(&g_fBody, BACKUP_TEXT) + dp(4), y + dp(28));
    y += dp(28 + 4);
    g_statusTop = y + dp(4);
    int by = dp(CH - 20 - 32);
    g_statusBottom = by - dp(14);
    SetRect(&g_rc[W_FLASH], x0, by, x1, by + dp(32));
    int dx = dp((CW - 400) / 2), dy = dp((CH - 176) / 2), db = dy + dp(176 - 20), dm = dp(CW / 2);
    SetRect(&g_dlg, dx, dy, dx + dp(400), dy + dp(176));
    SetRect(&g_rc[W_ACCEPT], dx + dp(24), db - dp(32), dm - dp(4), db);
    SetRect(&g_rc[W_REJECT], dm + dp(4), db - dp(32), dx + dp(400 - 24), db);
}
static BOOL ready(void) { return g_f[F_HOST].len && g_f[F_USER].len && g_f[F_PW].len; }
static BOOL enabled(int id) {
    if (g_busy) return FALSE;
    if (id >= W_ACCEPT) return g_ask;
    if (id == W_CHECK) return ready();
    if (isField(id) || id == W_BROWSE || id == W_BACKUP) return TRUE;
    if (!ready() || !g_known) return FALSE;
    if (id == W_FLASH) return g_file[0] != 0;
    int b = id >= W_BOOT0 ? id - W_BOOT0 : id - W_SAVE0;
    return g_bank[b].kind != K_EMPTY && !g_bank[b].cut && (id < W_BOOT0 || b != g_run);
}
static int hitTest(int x, int y) {
    POINT p = { x, y };
    for (int id = g_ask ? W_ACCEPT : 1; id < W_COUNT; id++) if (PtInRect(&g_rc[id], p) && enabled(id)) return id;
    return W_NONE;
}

// ---------- painting ----------
static void allFonts(void) {
    makeFonts();
    mkFont(&g_fTitle, 14, FW_SEMIBOLD);
}

static void drawField(int fi) {
    int id = W_F0 + fi;
    RECT b = g_rc[id];
    const Field* f = &g_f[fi];
    BOOL foc = g_focus == fi && !g_busy && g_active;
    double hv = anim(id, !g_busy && g_hot == id && !foc);
    double fo = anim(32 + id, foc);
    Col fill = g_busy ? ctlDisabled() : lerpCol(lerpCol(ctlFill(), ctlHover(), hv), g_dark ? mkc(30, 30, 30, 0.70) : mkc(255, 255, 255, 1.0), fo);
    fillRoundRect(b.left, b.top, b.right, b.bottom, dp(4), fill);
    strokeRoundRect(b.left, b.top, b.right, b.bottom, dp(4), 1, ctlStroke());
    int lw = fo > 0.5 ? max(2, dp(2)) : max(1, dp(1));
    Col line = lerpCol(g_dark ? mkc(255, 255, 255, 0.5442) : mkc(0, 0, 0, 0.4458), colOf(accentRGB(), 1.0), fo);
    fillRoundRect(b.left + dp(1), b.bottom - lw, b.right - dp(1), b.bottom, 0, line);
    RECT t = { b.left + dp(11), b.top, b.right - dp(11), b.bottom };
    if (!f->len) {
        drawText(&g_fBody, g_hint[fi], t, disabledRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (foc && g_caretOn) fillRect(t.left, b.top + dp(8), t.left + max(1, dp(1)), b.bottom - dp(8), colOf(textRGB(), 1));
        return;
    }
    int start = foc ? fieldStart(fi) : 0, sa, sb;
    selOf(f, &sa, &sb);
    sa = max(sa, start); sb = max(sb, start);
    COLORREF tc = g_busy ? disabledRGB() : textRGB();
    wchar_t s[128];
    if (!foc || sa == sb) {
        shown(fi, start, f->len, s);
        drawText(&g_fBody, s, t, tc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | (foc ? 0 : DT_END_ELLIPSIS));
    } else {
        int xs[3], cut[4] = { start, sa, sb, f->len }, x = t.left;
        for (int k = 0; k < 3; k++) { xs[k] = x; shown(fi, cut[k], cut[k + 1], s); x += textWidth(&g_fBody, s); }
        fillRect(xs[1], b.top + dp(7), min(xs[2], (int)t.right), b.bottom - dp(7), colOf(accentRGB(), 1.0));
        for (int k = 0; k < 3; k++) {
            if (cut[k + 1] <= cut[k] || xs[k] >= t.right) continue;
            shown(fi, cut[k], cut[k + 1], s);
            RECT r = { xs[k], t.top, t.right, t.bottom };
            drawText(&g_fBody, s, r, k == 1 ? onAccentRGB() : tc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
    }
    if (foc && g_caretOn) {
        shown(fi, start, f->caret, s);
        int cx = t.left + textWidth(&g_fBody, s);
        fillRect(cx, b.top + dp(8), cx + max(1, dp(1)), b.bottom - dp(8), colOf(textRGB(), 1));
    }
}

static void drawButton(int id, const wchar_t* label, BOOL accent) {
    RECT b = g_rc[id];
    BOOL en = enabled(id);
    double hv = anim(id, en && g_hot == id && (g_press == W_NONE || g_press == id));
    double pr = anim(32 + id, en && g_hot == id && g_press == id);
    COLORREF tc;
    if (accent && en) {
        fillRoundRect(b.left, b.top, b.right, b.bottom, dp(4), colOf(accentRGB(), 1.0 - 0.1 * hv - 0.1 * pr));
        fillRect(b.left + dp(4), b.bottom - 1, b.right - dp(4), b.bottom, mkc(0, 0, 0, g_dark ? 0.14 : 0.40));
        tc = pr > 0.5 ? (g_dark ? RGB(40, 40, 40) : RGB(230, 230, 230)) : onAccentRGB();
    } else if (accent) {
        fillRoundRect(b.left, b.top, b.right, b.bottom, dp(4), g_dark ? mkc(255, 255, 255, 0.1581) : mkc(0, 0, 0, 0.2169));
        tc = g_dark ? RGB(167, 167, 167) : RGB(255, 255, 255);
    } else {
        Col fill = en ? lerpCol(lerpCol(ctlFill(), ctlHover(), hv), ctlPressed(), pr) : ctlDisabled();
        fillRoundRect(b.left, b.top, b.right, b.bottom, dp(4), fill);
        strokeRoundRectElev(b.left, b.top, b.right, b.bottom, dp(4), 1, ctlStroke(), ctlStrokeBottom());
        tc = !en ? disabledRGB() : pr > 0.5 ? mutedRGB() : textRGB();
    }
    drawText(&g_fBody, label, b, tc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void drawCheckbox(int id, const wchar_t* label, BOOL on) {
    RECT b = g_rc[id];
    BOOL en = enabled(id);
    double hv = anim(id, en && g_hot == id && (g_press == W_NONE || g_press == id));
    int y = (b.top + b.bottom - dp(20)) / 2;
    RECT k = { b.left, y, b.left + dp(20), y + dp(20) }, t = { b.left + dp(28), b.top, b.right, b.bottom };
    if (on) {
        fillRoundRect(k.left, k.top, k.right, k.bottom, dp(4), en ? colOf(accentRGB(), 1.0 - 0.1 * hv) : g_dark ? mkc(255, 255, 255, 0.1581) : mkc(0, 0, 0, 0.2169));
        drawText(&g_fBody, L"\x2713", k, en ? onAccentRGB() : g_dark ? RGB(167, 167, 167) : RGB(255, 255, 255), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else {
        fillRoundRect(k.left, k.top, k.right, k.bottom, dp(4), en ? lerpCol(ctlFill(), ctlHover(), hv) : ctlDisabled());
        strokeRoundRect(k.left, k.top, k.right, k.bottom, dp(4), 1, colOf(en ? mutedRGB() : disabledRGB(), 1.0));
    }
    drawText(&g_fBody, label, t, en ? textRGB() : disabledRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
}

// a firmware bank: its state, what it holds, and its own buttons
static void drawBank(int b) {
    RECT r = g_bankRc[b];
    const Bank* k = &g_bank[b];
    BOOL run = g_known && b == g_run;
    fillRoundRect(r.left, r.top, r.right, r.bottom, dp(6), cardFill());
    strokeRoundRect(r.left, r.top, r.right, r.bottom, dp(6), 1, run ? colOf(accentRGB(), 1.0) : ctlStroke());
    wchar_t s[160], v[64];
    swprintf(s, 160, L"Bank %d%s", b, !g_known ? L"" : run ? L": running now" : L": not running");
    RECT t = { r.left + dp(14), r.top + dp(10), g_rc[W_SAVE0 + b].left - dp(8), r.top + dp(31) };
    drawText(&g_fTitle, s, t, !g_known || g_busy ? disabledRGB() : run ? accentRGB() : textRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    // the version up to its third number: the rest is build details
    swprintf(v, 64, L"%hs", k->ver);
    int dots = 0;
    for (wchar_t* c = v; *c; c++) if (*c == L'.' && ++dots == 3) { *c = 0; break; }
    if (!g_known) wcscpy(s, L"Click Check to see what's in it");
    else if (k->kind == K_EMPTY) wcscpy(s, L"Empty");
    else swprintf(s, 160, L"%s %s%s", kindName(g_dev, k->kind), v, k->cut ? L", incomplete" : L"");
    t.top = r.top + dp(31); t.bottom = r.top + dp(52);
    drawText(&g_fBody, s, t, g_busy ? disabledRGB() : mutedRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    drawButton(W_SAVE0 + b, L"Back up", FALSE);
    drawButton(W_BOOT0 + b, run ? L"Running" : g_arm == W_BOOT0 + b ? L"Click to confirm" : L"Boot this bank", FALSE);
}

// the dialog about a changed SSH key, over the dimmed window
static void drawAsk(RECT rc) {
    fillRect(0, 0, rc.right, rc.bottom, mkc(0, 0, 0, 0.45));
    fillRoundRect(g_dlg.left, g_dlg.top, g_dlg.right, g_dlg.bottom, dp(8), colOf(flyoutRGB(), 1));
    strokeRoundRect(g_dlg.left, g_dlg.top, g_dlg.right, g_dlg.bottom, dp(8), 1, flyoutStroke());
    RECT t = { g_dlg.left + dp(24), g_dlg.top + dp(20), g_dlg.right - dp(24), g_dlg.top + dp(46) };
    drawText(&g_fTitle, L"Accept the new SSH key?", t, textRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    wchar_t s[300];
    swprintf(s, 300, L"%s has a different SSH key than last time. That is normal for another ONU, or after new firmware.", g_f[F_HOST].buf);
    t.top = t.bottom + dp(6); t.bottom = g_rc[W_ACCEPT].top - dp(10);
    drawText(&g_fBody, s, t, mutedRGB(), DT_LEFT | DT_WORDBREAK);
    drawButton(W_ACCEPT, L"Accept", TRUE);
    drawButton(W_REJECT, L"Reject", FALSE);
}

static void renderMain(void) {
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    surfaceSize(&g_main, rc.right, rc.bottom);
    g_sf = &g_main;
    g_needFrame = FALSE;
    clearSurface(baseRGB(), !g_mica);

    for (int i = 0; i < NF; i++) {
        RECT f = g_rc[W_F0 + i];
        RECT t = { f.left, f.top - dp(24), f.right, f.top - dp(4) };
        drawText(&g_fTitle, g_keep && i == F_PW ? L"WaveOS password" : g_keep && i == F_USER ? L"WaveOS username" : g_label[i], t, textRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        drawField(i);
    }
    RECT bt = { dp(20), g_bankRc[0].top - dp(24), dp(CW - 20), g_bankRc[0].top - dp(4) };
    wchar_t banks[60];
    swprintf(banks, 60, g_known ? L"%s: firmware banks" : L"Firmware banks", devName(g_dev));
    drawText(&g_fTitle, banks, bt, textRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawBank(0);
    drawBank(1);
    RECT ft = { g_fileRc.left, g_fileRc.top - dp(24), g_fileRc.right, g_fileRc.top - dp(4) }, fr = { g_fileRc.left + dp(11), g_fileRc.top, g_fileRc.right - dp(11), g_fileRc.bottom };
    drawText(&g_fTitle, L"Image file", ft, textRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    fillRoundRect(g_fileRc.left, g_fileRc.top, g_fileRc.right, g_fileRc.bottom, dp(4), g_busy ? ctlDisabled() : ctlFill());
    strokeRoundRect(g_fileRc.left, g_fileRc.top, g_fileRc.right, g_fileRc.bottom, dp(4), 1, ctlStroke());
    drawText(&g_fBody, g_file[0] ? g_fileText : L"Choose a file, or drop it here", fr, g_file[0] && !g_busy ? textRGB() : disabledRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    int hotBox = g_hot;
    if (g_ask) g_hot = W_NONE;
    drawCheckbox(W_BACKUP, BACKUP_TEXT, g_backup);
    g_hot = hotBox;
    // what happened: a card, red-tinted for an error
    RECT s = { dp(20), g_statusTop, dp(CW - 20), g_statusBottom };
    s.bottom = min(s.bottom, s.top + 2 * dp(10) + 1 + max(textHeight(&g_fBody, g_status, s.right - s.left - dp(28)), dp(20)) + (g_busy ? dp(19) : 0));
    fillRoundRect(s.left, s.top, s.right, s.bottom, dp(8), g_err ? (g_dark ? mkc(68, 39, 38, 1) : mkc(253, 231, 233, 1)) : cardFill());
    strokeRoundRect(s.left, s.top, s.right, s.bottom, dp(8), 1, cardStroke());
    RECT st = { s.left + dp(14), s.top + dp(10), s.right - dp(14), s.bottom - dp(10) };
    if (g_busy) {                                                // the progress, along the card's lower edge
        int y1 = s.bottom - dp(10), y0 = y1 - dp(3), w = st.right - st.left;
        fillRoundRect(st.left, y0, st.right, y1, dp(1.5), ctlStrokeBottom());
        fillRoundRect(st.left, y0, st.left + max(dp(4), w * g_percent / 100), y1, dp(1.5), colOf(accentRGB(), 1.0));
        st.bottom = y0 - dp(6);
    }
    drawText(&g_fBody, g_status, st, g_err ? textRGB() : mutedRGB(), DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS);

    wchar_t l[60];
    int hot = g_hot;
    if (g_ask) g_hot = W_NONE;                                   // the dialog alone answers the mouse
    drawButton(W_CHECK, g_keep ? L"Keep WaveOS" : L"Check", !g_known);
    drawButton(W_BROWSE, L"Browse…", FALSE);
    swprintf(l, 60, g_known ? L"Flash image to Bank %d" : L"Flash image", 1 - g_run);
    drawButton(W_FLASH, g_busy ? L"Working…" : g_arm == W_FLASH ? L"Click to confirm" : l, g_known);
    g_hot = hot;
    if (g_ask) drawAsk(rc);

    if (g_needFrame) SetTimer(g_hwnd, TIMER_ANIM, 16, NULL);
    else KillTimer(g_hwnd, TIMER_ANIM);
}

// ---------- the work ----------
static void say(Job* j, int percent, const wchar_t* text) {
    (void)j;
    if (!g_hwnd) { wprintf(L"%3d%%  %ls\n", percent, text); fflush(stdout); return; }
    PostMessageW(g_hwnd, WM_APP_STEP, percent, (LPARAM)_wcsdup(text));
}
// Waiting for an OS to start: the window counts the seconds itself, as one look at the ONU can take several.
static ULONGLONG g_waitFrom;                                     // 0: not waiting
static const wchar_t* g_waitOs;
static void waitText(void) {
    int sec = (int)((GetTickCount64() - g_waitFrom) / 1000);
    swprintf(g_status, 1000, sec < 60 ? L"Waiting for %ls to start… %d s" : L"Waiting for %ls to start… %d s\nIf your router reaches the ONU through a script, run that script again now.", g_waitOs, sec);
}
static void sayWait(Job* j, int percent, const wchar_t* os, ULONGLONG from) {     // os: a literal
    wchar_t t[100];
    if (g_hwnd) { PostMessageW(g_hwnd, WM_APP_WAIT, percent, (LPARAM)os); return; }
    swprintf(t, 100, L"Waiting for %ls to start… %d s", os, (int)((GetTickCount64() - from) / 1000));
    say(j, percent, t);
}
static DWORD WINAPI jobThread(LPVOID p) {
    Job* j = (Job*)p;
    runJob(j);
    PostMessageW(g_hwnd, WM_APP_DONE, 0, (LPARAM)j);
    return 0;
}

static void forgetBanks(void) {
    g_keep = FALSE;                                              // another address
    if (!g_known) return;
    g_known = FALSE;
    g_arm = 0;
    KillTimer(g_hwnd, TIMER_ARM);
    defaultStatus();
}
static void disarm(void) {
    if (!g_arm) return;
    g_arm = 0;
    KillTimer(g_hwnd, TIMER_ARM);
    defaultStatus();
}
static void chooseFile(const wchar_t* path) {
    Image im;
    const wchar_t* why = imgLoad(path, &im);
    disarm();
    if (why) { g_err = TRUE; g_file[0] = 0; wcscpy(g_status, why); redraw(); return; }
    lstrcpynW(g_file, path, MAX_PATH);
    const wchar_t* base = wcsrchr(path, L'\\');
    g_fileKind = im.kind; g_fileDev = im.dev;
    swprintf(g_fileText, 200, L"%s: %s %hs (%.110s)", devName(im.dev), kindName(im.dev, im.kind), im.ver, base ? base + 1 : path);
    imgFree(&im);
    defaultStatus();
    redraw();
}
static void browse(void) {
    wchar_t p[MAX_PATH] = L"";
    OPENFILENAMEW o = { sizeof o };
    o.hwndOwner = g_hwnd;
    o.lpstrFilter = L"WaveOS or LocoOS (*.bin)\0*.bin\0Ubiquiti firmware (*.img)\0*.img\0";
    o.lpstrFile = p;
    o.nMaxFile = MAX_PATH;
    o.lpstrTitle = L"Choose a firmware image";
    o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&o)) chooseFile(p);
}

static void launch(int op, int bank);
static void start(int op, int bank) {
    int btn = op == OP_CHECK ? W_CHECK : op == OP_SAVE ? W_SAVE0 + bank : op == OP_START ? W_BOOT0 + bank : W_FLASH;
    if (!enabled(btn)) return;
    if (op == OP_FLASH && g_fileDev != g_dev) {                  // the other ONU's file
        disarm();
        g_err = TRUE;
        swprintf(g_status, 1000, L"This file is for the %s, but this ONU is a %s. Choose a file for the %s.", devName(g_fileDev), devName(g_dev), devName(g_dev));
        redraw();
        return;
    }
    int id = op == OP_FLASH || op == OP_START ? btn : 0;
    if (id && g_arm != id) {                                     // these restart the ONU: a second click within 8 s
        g_arm = id;
        g_err = FALSE;
        const Bank* k = &g_bank[bank];
        wchar_t what[160];
        const wchar_t* keep = g_dev == D_LOCO ? L" The app then waits until LocoOS keeps itself." : g_bank[g_run].kind == K_REEF ? L" The app then waits until WaveOS keeps itself." : L" Then type your WaveOS password here within 5 minutes, or it goes back.";
        const wchar_t* over = g_backup ? L"This backs up the whole ONU, then overwrites" : L"Without a backup, this overwrites";
        if (k->kind) swprintf(what, 160, L"%s %hs", kindName(g_dev, k->kind), k->ver); else wcscpy(what, L"nothing");
        if (op == OP_START) swprintf(g_status, 1000, L"This restarts the ONU into bank %d: %s. The internet on this line goes down for a few minutes.%s Click again to start.",
            bank, what, k->kind == K_REEF ? keep : L"");
        else if (g_fileKind == K_STOCK) swprintf(g_status, 1000, L"%s bank %d, which holds %s. Click again to start.", over, bank, what);
        else swprintf(g_status, 1000, L"%s bank %d, which holds %s. %s then starts on trial, and the internet on this line goes down for a few minutes.%s Click again to start.", over, bank, what, osName(g_dev), keep);
        SetTimer(g_hwnd, TIMER_ARM, 8000, NULL);
        redraw();
        return;
    }
    g_arm = 0;
    KillTimer(g_hwnd, TIMER_ARM);
    savePrefs();
    launch(op, bank);
}

static void launch(int op, int bank) {
    Job* j = (Job*)calloc(1, sizeof(Job));
    j->op = op;
    j->target = bank;
    wcscpy(j->file, g_file);
    j->port = 22;
    j->webPort = 80;
    lstrcpynW(j->host, g_f[F_HOST].buf, 128);
    lstrcpynW(j->user, g_f[F_USER].buf, 64);
    lstrcpynW(j->pw, g_f[F_PW].buf, 128);
    j->forgetKey = g_keyChanged;
    j->keep = g_keep;
    j->noBackup = !g_backup;
    g_percent = 0;
    g_busy = TRUE;
    g_err = FALSE;
    swprintf(g_status, 1000, L"Connecting to %s…", j->host);
    redraw();
    HANDLE t = CreateThread(NULL, 0, jobThread, j, 0, NULL);
    if (t) CloseHandle(t);
    else { g_busy = FALSE; free(j); }
}

static void onDone(Job* j) {
    g_busy = FALSE;
    g_err = j->err;
    g_keyChanged = FALSE;
    if (j->keyChanged) {                                         // ask, then go on; a job the ONU already worked on is not run twice
        g_ask = TRUE;
        g_askOp = j->talked ? OP_CHECK : j->op;
        g_askBank = j->target;
        g_press = g_hot = W_NONE;
    }
    if (j->known || j->op != OP_CHECK || !j->err) {
        g_known = j->known;
        g_run = j->run; g_dev = j->dev;
        memcpy(g_bank, j->bank, sizeof g_bank);
    } else g_known = FALSE;
    wcscpy(g_status, j->msg);
    if (j->keep && !g_keep) {                                    // WaveOS has its own login, and its own SSH key
        g_oldUser = g_f[F_USER];
        wcscpy(g_f[F_USER].buf, L"admin");
        g_f[F_USER].len = g_f[F_USER].caret = g_f[F_USER].anchor = 5;
        SecureZeroMemory(&g_f[F_PW], sizeof g_f[F_PW]);
        g_focus = F_PW;
        g_keyChanged = TRUE;
    } else if (j->gone && g_keep) {
        g_f[F_USER] = g_oldUser;
        SecureZeroMemory(&g_f[F_PW], sizeof g_f[F_PW]);
        g_focus = F_PW;
        g_keyChanged = TRUE;
    }
    g_keep = j->keep;
    free(j);
    FlashWindow(g_hwnd, TRUE);
    redraw();
}

static void answer(BOOL accept) {
    g_ask = FALSE;
    g_press = g_hot = W_NONE;
    if (accept) { g_keyChanged = TRUE; launch(g_askOp, g_askBank); return; }
    g_err = TRUE;
    wcscpy(g_status, L"The new SSH key was rejected. Nothing was changed on the ONU.");
    redraw();
}

static void clicked(int id) {
    if (id == W_ACCEPT || id == W_REJECT) { answer(id == W_ACCEPT); return; }
    if (id == W_CHECK) start(OP_CHECK, 0);
    else if (id == W_SAVE0 || id == W_SAVE1) start(OP_SAVE, id - W_SAVE0);
    else if (id == W_BOOT0 || id == W_BOOT1) start(OP_START, id - W_BOOT0);
    else if (id == W_FLASH) start(OP_FLASH, 1 - g_run);
    else if (id == W_BROWSE) browse();
    else if (id == W_BACKUP) { disarm(); g_backup = !g_backup; savePrefs(); redraw(); }
}

// ---------- window ----------
typedef HRESULT (WINAPI *PFN_DwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);
typedef HRESULT (WINAPI *PFN_DwmExtendFrameIntoClientArea)(HWND, const MARGINS*);
static PFN_DwmSetWindowAttribute pDwmSetWindowAttribute;
static PFN_DwmExtendFrameIntoClientArea pDwmExtendFrame;

static void chooseLook(void) {
    HMODULE dwm = LoadLibraryExW(L"dwmapi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (dwm) {
        pDwmSetWindowAttribute = (PFN_DwmSetWindowAttribute)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
        pDwmExtendFrame = (PFN_DwmExtendFrameIntoClientArea)(void*)GetProcAddress(dwm, "DwmExtendFrameIntoClientArea");
    }
    g_dwmOn = pDwmSetWindowAttribute != NULL;
    g_gdiText = !textInit();
    typedef LONG (WINAPI *PFN_RtlGetVersion)(OSVERSIONINFOW*);
    PFN_RtlGetVersion rgv = (PFN_RtlGetVersion)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    OSVERSIONINFOW v = { sizeof v };
    if (rgv) rgv(&v);
    g_mica = g_dwmOn && !g_gdiText && v.dwBuildNumber >= 22000;
}

static void applyDwmTheme(HWND h) {
    if (!pDwmSetWindowAttribute) return;
    BOOL dark = g_dark;
    if (FAILED(pDwmSetWindowAttribute(h, 20, &dark, sizeof dark))) pDwmSetWindowAttribute(h, 19, &dark, sizeof dark);
    if (!g_mica) return;
    int backdrop = 2;
    pDwmSetWindowAttribute(h, 38, &backdrop, sizeof backdrop);
    MARGINS m = { -1, -1, -1, -1 };
    if (pDwmExtendFrame) pDwmExtendFrame(h, &m);
}

#define WSTYLE (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX)

static void fitWindow(void) {
    RECT r = { 0, 0, dp(CW), dp(CH) };
    typedef BOOL (WINAPI *PFN_Adjust)(LPRECT, DWORD, BOOL, DWORD, UINT);
    PFN_Adjust adj = (PFN_Adjust)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi");
    if (adj) adj(&r, WSTYLE, FALSE, 0, g_dpi); else AdjustWindowRectEx(&r, WSTYLE, FALSE, 0);
    SetWindowPos(g_hwnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void caretReset(void) {
    g_caretOn = TRUE;
    SetTimer(g_hwnd, TIMER_CARET, GetCaretBlinkTime(), NULL);
}

static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        g_hwnd = h;
        g_dpi = (int)GetDpiForWindow(h);
        allFonts();
        layout();
        fitWindow();
        applyDwmTheme(h);
        // the password box first when the rest is remembered
        g_focus = g_f[F_HOST].len && g_f[F_USER].len ? F_PW : F_HOST;
        caretReset();
        DragAcceptFiles(h, TRUE);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        renderMain();
        BitBlt(dc, 0, 0, g_main.w, g_main.h, g_main.dc, 0, 0, SRCCOPY);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ACTIVATE:
        g_active = LOWORD(wp) != WA_INACTIVE;
        redraw();
        break;
    case WM_DPICHANGED: {
        g_dpi = HIWORD(wp);
        allFonts();
        layout();
        const RECT* r = (const RECT*)lp;
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        fitWindow();
        redraw();
        return 0;
    }
    case WM_SETTINGCHANGE:
        if (lp && !wcscmp((const wchar_t*)lp, L"ImmersiveColorSet")) {
            if (!g_forceTheme) g_dark = readDarkTheme();
            readAccent();
            applyDwmTheme(h);
            redraw();
        }
        return 0;
    case WM_DWMCOLORIZATIONCOLORCHANGED:
        readAccent();
        redraw();
        return 0;
    case WM_TIMER:
        if (wp == TIMER_CARET) g_caretOn = !g_caretOn;
        else if (wp == TIMER_ARM) { KillTimer(h, TIMER_ARM); g_arm = 0; defaultStatus(); }
        else if (wp == TIMER_WAIT && g_waitFrom) waitText();
        redraw();
        return 0;
    case WM_MOUSEMOVE: {
        if (g_drag >= 0) {
            Field* f = &g_f[g_drag];
            int p = fieldHit(g_drag, (short)LOWORD(lp));
            if (p != f->caret) { f->caret = p; caretReset(); redraw(); }
        }
        int id = hitTest((short)LOWORD(lp), (short)HIWORD(lp));
        if (id != g_hot) { g_hot = id; redraw(); }
        TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 };
        TrackMouseEvent(&t);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (g_hot) { g_hot = W_NONE; redraw(); }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && isField(g_hot)) { SetCursor(LoadCursorW(NULL, IDC_IBEAM)); return TRUE; }
        break;
    case WM_LBUTTONDOWN: {
        int x = (short)LOWORD(lp), id = hitTest(x, (short)HIWORD(lp));
        g_press = id;
        if (isField(id)) {
            int fi = id - W_F0;
            Field* f = &g_f[fi];
            BOOL keep = g_focus == fi && GetKeyState(VK_SHIFT) < 0;
            g_focus = fi;
            f->caret = fieldHit(fi, x);
            if (!keep) f->anchor = f->caret;
            g_drag = fi;
            caretReset();
        }
        if (id) SetCapture(h);
        redraw();
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        int x = (short)LOWORD(lp), id = hitTest(x, (short)HIWORD(lp));
        if (isField(id)) { g_focus = id - W_F0; fieldSelAll(g_focus); g_drag = -1; caretReset(); redraw(); }
        return 0;
    }
    case WM_LBUTTONUP: {
        int id = hitTest((short)LOWORD(lp), (short)HIWORD(lp)), was = g_press;
        g_press = W_NONE;
        g_drag = -1;
        if (GetCapture() == h) ReleaseCapture();
        redraw();
        if (was && id == was) clicked(id);
        return 0;
    }
    case WM_CAPTURECHANGED:
        g_drag = -1;
        if (g_press) { g_press = W_NONE; redraw(); }
        return 0;
    case WM_KEYDOWN: {
        if (g_ask) { if ((wp == VK_RETURN || wp == VK_ESCAPE) && !(lp & 1 << 30)) answer(wp == VK_RETURN); return 0; }
        if (wp == VK_ESCAPE) { PostMessageW(h, WM_CLOSE, 0, 0); return 0; }
        if (wp == VK_RETURN) { start(OP_CHECK, 0); return 0; }
        if (wp == VK_TAB) {
            g_focus = (g_focus + (GetKeyState(VK_SHIFT) < 0 ? NF - 1 : 1)) % NF;
            fieldSelAll(g_focus);
            caretReset();
            redraw();
            return 0;
        }
        if (g_busy) return 0;
        Field* f = &g_f[g_focus];
        BOOL shift = GetKeyState(VK_SHIFT) < 0;
        int a, b;
        selOf(f, &a, &b);
        switch (wp) {
        case VK_LEFT: f->caret = (a != b && !shift) ? a : max(0, f->caret - 1); break;
        case VK_RIGHT: f->caret = (a != b && !shift) ? b : min(f->len, f->caret + 1); break;
        case VK_HOME: f->caret = 0; break;
        case VK_END: f->caret = f->len; break;
        case VK_DELETE:
            if (!fieldDelSel(f) && f->caret < f->len) {
                memmove(f->buf + f->caret, f->buf + f->caret + 1, (f->len - f->caret) * sizeof(wchar_t));
                f->len--;
                if (g_focus == F_HOST) forgetBanks();
            }
            shift = FALSE;
            break;
        default: return 0;
        }
        if (!shift) f->anchor = f->caret;
        caretReset();
        redraw();
        return 0;
    }
    case WM_CHAR: {
        if (g_busy || g_ask) return 0;
        Field* f = &g_f[g_focus];
        wchar_t c = (wchar_t)wp;
        if (c == 1) fieldSelAll(g_focus);
        else if (c == 3) fieldCopy(g_focus);
        else if (c == 0x16) fieldPaste(g_focus);
        else if (c == 0x18) { int a, b; selOf(f, &a, &b); if (a == b) fieldSelAll(g_focus); fieldCopy(g_focus); if (g_focus != F_PW) fieldDelSel(f); }
        else if (c == 8 || c == 0x7F) {
            if (!fieldDelSel(f) && f->caret > 0) {
                memmove(f->buf + f->caret - 1, f->buf + f->caret, (f->len - f->caret + 1) * sizeof(wchar_t));
                f->len--;
                f->caret = f->anchor = f->caret - 1;
            }
        } else if (c >= L' ') { wchar_t s[2] = { c, 0 }; fieldInsert(g_focus, s); }
        else return 0;
        if (g_focus == F_HOST) { g_keyChanged = FALSE; forgetBanks(); }
        caretReset();
        redraw();
        return 0;
    }
    case WM_DROPFILES: {
        wchar_t p[MAX_PATH];
        if (!g_busy && !g_ask && DragQueryFileW((HDROP)wp, 0, p, MAX_PATH)) chooseFile(p);
        DragFinish((HDROP)wp);
        return 0;
    }
    case WM_APP_WAIT:
        g_percent = (int)wp;
        if (!g_waitFrom) { g_waitFrom = GetTickCount64(); SetTimer(h, TIMER_WAIT, 200, NULL); }
        g_waitOs = (const wchar_t*)lp;
        waitText();
        redraw();
        return 0;
    case WM_APP_STEP:
        KillTimer(h, TIMER_WAIT); g_waitFrom = 0;
        g_percent = (int)wp;
        lstrcpynW(g_status, (const wchar_t*)lp, 1000);
        free((void*)lp);
        redraw();
        return 0;
    case WM_APP_DONE:
        KillTimer(h, TIMER_WAIT); g_waitFrom = 0;
        onDone((Job*)lp);
        return 0;
    case WM_CLOSE:
        if (g_busy) return 0;                                    // let the ONU finish what it's doing
        break;
    case WM_DESTROY:
        SecureZeroMemory(g_f[F_PW].buf, sizeof g_f[F_PW].buf);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// ---------- PNG (stored deflate, for --snap) ----------
static unsigned long crcTable[256];
static unsigned long crc32buf(unsigned long c, const BYTE* b, size_t n) {
    if (!crcTable[1]) for (unsigned i = 0; i < 256; i++) { unsigned long k = i; for (int j = 0; j < 8; j++) k = k & 1 ? 0xEDB88320UL ^ (k >> 1) : k >> 1; crcTable[i] = k; }
    c ^= 0xFFFFFFFFUL;
    for (size_t i = 0; i < n; i++) c = crcTable[(c ^ b[i]) & 255] ^ (c >> 8);
    return c ^ 0xFFFFFFFFUL;
}
static void be32(BYTE* p, unsigned long v) { p[0] = (BYTE)(v >> 24); p[1] = (BYTE)(v >> 16); p[2] = (BYTE)(v >> 8); p[3] = (BYTE)v; }
static void pngChunk(FILE* f, const char* type, const BYTE* data, unsigned long n) {
    BYTE hd[8]; be32(hd, n); memcpy(hd + 4, type, 4);
    fwrite(hd, 1, 8, f);
    if (n) fwrite(data, 1, n, f);
    unsigned long c = crc32buf(0, (const BYTE*)type, 4);
    c = crc32buf(c, data, n);
    BYTE t[4]; be32(t, c); fwrite(t, 1, 4, f);
}
static BOOL writePng(const wchar_t* path, const BYTE* bgra, int w, int h) {
    size_t raw = (size_t)(w * 3 + 1) * h;
    BYTE* r = (BYTE*)malloc(raw);
    for (int y = 0; y < h; y++) {
        BYTE* d = r + (size_t)y * (w * 3 + 1);
        *d++ = 0;
        for (int x = 0; x < w; x++) { const BYTE* s = bgra + ((size_t)y * w + x) * 4; *d++ = s[2]; *d++ = s[1]; *d++ = s[0]; }
    }
    size_t blocks = (raw + 65534) / 65535;
    BYTE* z = (BYTE*)malloc(2 + raw + blocks * 5 + 4);
    size_t o = 0;
    z[o++] = 0x78; z[o++] = 0x01;
    unsigned long a = 1, b = 0;
    for (size_t i = 0; i < raw; i += 65535) {
        size_t n = raw - i < 65535 ? raw - i : 65535;
        z[o++] = (i + n >= raw) ? 1 : 0;
        z[o++] = (BYTE)n; z[o++] = (BYTE)(n >> 8); z[o++] = (BYTE)~n; z[o++] = (BYTE)(~n >> 8);
        memcpy(z + o, r + i, n); o += n;
        for (size_t k = 0; k < n; k++) { a = (a + r[i + k]) % 65521; b = (b + a) % 65521; }
    }
    be32(z + o, (b << 16) | a); o += 4;
    FILE* f = _wfopen(path, L"wb");
    if (!f) { free(r); free(z); return FALSE; }
    static const BYTE sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    fwrite(sig, 1, 8, f);
    BYTE ihdr[13]; be32(ihdr, w); be32(ihdr + 4, h); ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = ihdr[11] = ihdr[12] = 0;
    pngChunk(f, "IHDR", ihdr, 13);
    pngChunk(f, "IDAT", z, (unsigned long)o);
    pngChunk(f, "IEND", NULL, 0);
    fclose(f);
    free(r); free(z);
    return TRUE;
}
static void snapAll(const wchar_t* dir) {
    for (int theme = 0; theme < 2; theme++) {
        g_dark = theme == 0;
        renderMain();
        int w = g_main.w, h = g_main.h;
        BYTE* out = (BYTE*)malloc((size_t)w * h * 4);
        COLORREF base = baseRGB();
        int bc[3] = { GetBValue(base), GetGValue(base), GetRValue(base) };
        for (int i = 0; i < w * h; i++) {
            const BYTE* s = (const BYTE*)g_main.bits + i * 4;
            for (int k = 0; k < 3; k++) out[i * 4 + k] = (BYTE)min(255, s[k] + bc[k] * (255 - s[3]) / 255);
        }
        wchar_t path[MAX_PATH];
        swprintf(path, MAX_PATH, L"%s\\%s.png", dir, g_dark ? L"dark" : L"light");
        writePng(path, out, w, h);
        free(out);
    }
}

static const wchar_t* argVal(int argc, wchar_t** argv, const wchar_t* name) {
    size_t n = wcslen(name);
    for (int i = 1; i < argc; i++) if (!_wcsnicmp(argv[i], name, n) && argv[i][n] == L'=') return argv[i] + n + 1;
    return NULL;
}
static BOOL argFlag(int argc, wchar_t** argv, const wchar_t* name) {
    for (int i = 1; i < argc; i++) if (!_wcsicmp(argv[i], name)) return TRUE;
    return FALSE;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show) {
    (void)prev; (void)cmd;
    wchar_t ap[4] = L"";
    if (GetEnvironmentVariableW(L"ONUFLASH_ASKPASS", ap, 4) && !wcscmp(ap, L"1")) return askpassMain();

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const wchar_t* v;
    if ((v = argVal(argc, argv, L"--run"))) {
        const wchar_t* of = argVal(argc, argv, L"--out");
        if (of) _wfreopen(of, L"w, ccs=UTF-8", stdout);
        else if (AttachConsole(ATTACH_PARENT_PROCESS)) freopen("CONOUT$", "w", stdout);
        Job* j = (Job*)calloc(1, sizeof(Job));
        j->op = !_wcsicmp(v, L"flash") ? OP_FLASH : !_wcsicmp(v, L"save") ? OP_SAVE : !_wcsicmp(v, L"start") ? OP_START : OP_CHECK;
        const wchar_t* a;
        j->target = (a = argVal(argc, argv, L"--bank")) && !wcscmp(a, L"1") ? 1 : 0;
        lstrcpynW(j->file, (a = argVal(argc, argv, L"--file")) ? a : L"", MAX_PATH);
        lstrcpynW(j->host, (a = argVal(argc, argv, L"--host")) ? a : L"", 128);
        lstrcpynW(j->user, (a = argVal(argc, argv, L"--user")) ? a : L"ubnt", 64);
        j->port = (a = argVal(argc, argv, L"--port")) ? _wtoi(a) : 22;
        j->webPort = (a = argVal(argc, argv, L"--web")) ? _wtoi(a) : 80;
        j->forgetKey = argFlag(argc, argv, L"--trust");
        j->keep = argFlag(argc, argv, L"--keep");
        j->noBackup = argFlag(argc, argv, L"--no-backup");
        j->noOpen = TRUE;
        GetEnvironmentVariableW(L"ONUFLASH_PW", j->pw, 128);
        SetEnvironmentVariableW(L"ONUFLASH_PW", NULL);
        runJob(j);
        wprintf(L"%ls\n%ls\n", j->err ? L"FAILED" : L"OK", j->msg);
        fflush(stdout);
        return j->err ? 1 : 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    chooseLook();
    g_dark = readDarkTheme();
    if (argFlag(argc, argv, L"--dark")) { g_dark = TRUE; g_forceTheme = TRUE; }
    if (argFlag(argc, argv, L"--light")) { g_dark = FALSE; g_forceTheme = TRUE; }
    readAccent();
    loadPrefs();
    defaultStatus();

    WNDCLASSEXW wc = { sizeof wc };
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"OnuFlasher";
    RegisterClassExW(&wc);

    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    HWND h = CreateWindowExW(0, wc.lpszClassName, APP_NAME, WSTYLE, work.left + 40, work.top + 40, 400, 300, NULL, NULL, inst, NULL);
    if (!h) return 1;
    RECT r;
    GetWindowRect(h, &r);
    SetWindowPos(h, NULL, (work.left + work.right - (r.right - r.left)) / 2, (work.top + work.bottom - (r.bottom - r.top)) / 2, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if ((v = argVal(argc, argv, L"--snap"))) {
        if (argFlag(argc, argv, L"--sample")) {                     // as after a check
            g_known = TRUE; g_run = 1; g_dev = argFlag(argc, argv, L"--loco") ? D_LOCO : D_WAVE; wcscpy(g_f[F_HOST].buf, L"192.168.0.1"); g_f[F_HOST].len = 11;
            g_bank[0] = (Bank){ K_REEF, FALSE, "v1.0" };
            g_bank[1] = (Bank){ K_STOCK, FALSE, "v4.11.1.808-e79.261118.0927" };
            wcscpy(g_f[F_PW].buf, L"password"); g_f[F_PW].len = 8;
            if (argVal(argc, argv, L"--file")) chooseFile(argVal(argc, argv, L"--file"));
            defaultStatus();
            g_ask = argFlag(argc, argv, L"--ask");
            g_backup = !argFlag(argc, argv, L"--no-backup");
            if (argFlag(argc, argv, L"--keep")) {                    // as after WaveOS started on trial
                Job* j = (Job*)calloc(1, sizeof(Job));
                j->keep = TRUE; j->op = OP_FLASH;
                wcscpy(j->msg, L"WaveOS v1.12.3 is running, on trial. To keep it, type your WaveOS password above and click Keep WaveOS before 10:11.\nFirst time? Open https://192.168.0.1 and set your password first (original ReefOS: sign in there as root / admin).\nBackup: C:\\Users\\Me\\Desktop\\ONU Flasher\\Full backup Wave Fiber UBNT00000001 2026-12-24 092021");
                onDone(j);
            }
        }
        const wchar_t* tx = argVal(argc, argv, L"--text");          // with this status, as while working
        if (tx) { lstrcpynW(g_status, tx, 1000); g_busy = argFlag(argc, argv, L"--busy"); g_percent = 40; }
        snapAll(v);
        DestroyWindow(h);
        return 0;
    }
    ShowWindow(h, show);
    UpdateWindow(h);
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
