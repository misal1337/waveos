// The seconds while an OS starts, in the real window's own code: a pretend job looks at the ONU every 5 s, as a slow connection does,
// and the status is read every 100 ms. No second may be left out. Build and run: see test-wait in ..\..\test.sh
#define wWinMain appMain
#include "../main.c"
#undef wWinMain
static DWORD WINAPI slowJob(LPVOID p) {
    (void)p; ULONGLONG t0 = GetTickCount64();
    while (GetTickCount64() - t0 < 16000) { sayWait(NULL, 88, L"WaveOS", t0); Sleep(5000); }
    say(NULL, 97, L"done"); return 0;
}
int wmain(void) {
    HWND h = NULL; HANDLE app = NULL; (void)app;
    extern DWORD WINAPI appThread(LPVOID);
    app = CreateThread(NULL, 0, appThread, NULL, 0, NULL);
    for (int i = 0; i < 100 && !(h = g_hwnd); i++) Sleep(50);
    if (!h) { puts("FAIL no window"); return 1; }
    Sleep(500); CreateThread(NULL, 0, slowJob, NULL, 0, NULL);
    int last = -1, bad = 0; ULONGLONG t = GetTickCount64();
    while (GetTickCount64() - t < 25000) {
        Sleep(100);
        wchar_t* e = wcsstr(g_status, L"… ");
        if (!wcscmp(g_status, L"done")) break;
        if (!e || wcsncmp(g_status, L"Waiting", 7)) continue;
        int s = _wtoi(e + 2);
        if (s != last) { printf("%d ", s); if (s != last + 1) bad++; last = s; }
    }
    int ok = !bad && last >= 14 && !g_waitFrom && !wcscmp(g_status, L"done");
    printf("\n%s wait-counter\n", ok ? "ok  " : "FAIL"); fflush(stdout); ExitProcess(!ok);
}
DWORD WINAPI appThread(LPVOID p) { (void)p; appMain(GetModuleHandleW(NULL), NULL, L"", SW_HIDE); return 0; }
