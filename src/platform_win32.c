/* Backend nativo para Windows 10/11 (Win32 + GDI + waveOut + XInput).
 * Nao depende de nenhuma DLL fora do sistema: o .exe e portatil. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <mmsystem.h>
#include "nes.h"

#define NBUF 8
static HWND hwnd; static int running = 1, fullscreen_now, capturing;
static WINDOWPLACEMENT saved_wp; static DWORD saved_style;
static const u32 *last_img; static int last_w = 256, last_h = 240;
static HWAVEOUT hwo; static WAVEHDR wh[NBUF]; static int16_t wbuf[NBUF][2048]; static int wnext;
static LARGE_INTEGER qpf, next_t;
static HANDLE htimer;
static WORD xpad_prev;
typedef HANDLE (WINAPI *PCreateTimerEx)(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);
typedef struct { DWORD pkt; WORD btn; BYTE lt, rt; SHORT lx, ly, rx, ry; } XSTATE;
typedef DWORD (WINAPI *XGetState)(DWORD, XSTATE *);
static XGetState xget;

static int xread(XSTATE *st) { memset(st, 0, sizeof *st); return xget && xget(0, st) == 0; }

static void paint(HDC dc) {
    RECT rc; GetClientRect(hwnd, &rc);
    int cw = rc.right, ch = rc.bottom; if (cw < 1 || ch < 1) return;
    int dw = cw * 240 < ch * 256 ? cw : ch * 256 / 240;
    int dh = dw * 240 / 256;
    int dx = (cw - dw) / 2, dy = (ch - dh) / 2;
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RECT r1 = {0, 0, cw, dy}, r2 = {0, dy + dh, cw, ch}, r3 = {0, dy, dx, dy + dh}, r4 = {dx + dw, dy, cw, dy + dh};
    FillRect(dc, &r1, black); FillRect(dc, &r2, black); FillRect(dc, &r3, black); FillRect(dc, &r4, black);
    if (!last_img) return;
    BITMAPINFO bi; memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = last_w; bi.bmiHeader.biHeight = -last_h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchDIBits(dc, dx, dy, dw, dh, 0, 0, last_w, last_h, last_img, &bi, DIB_RGB_COLORS, SRCCOPY);
}

static void toggle_fullscreen(void) {
    if (!fullscreen_now) {
        saved_wp.length = sizeof saved_wp; GetWindowPlacement(hwnd, &saved_wp);
        saved_style = GetWindowLong(hwnd, GWL_STYLE);
        MONITORINFO mi = {sizeof mi}; GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLong(hwnd, GWL_STYLE, saved_style & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        ShowCursor(FALSE);
    } else {
        SetWindowLong(hwnd, GWL_STYLE, saved_style);
        SetWindowPlacement(hwnd, &saved_wp);
        SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        ShowCursor(TRUE);
    }
    fullscreen_now = !fullscreen_now;
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CLOSE: running = 0; return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); paint(dc); EndPaint(h, &ps); return 0; }
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) { if (capturing) return 0; if (fullscreen_now) toggle_fullscreen(); else running = 0; return 0; }
        if (w == VK_F11 && !(l & (1 << 30))) { toggle_fullscreen(); return 0; }
        break;
    case WM_SYSKEYDOWN:
        if (w == VK_RETURN && !(l & (1 << 30))) { toggle_fullscreen(); return 0; }
        break;
    }
    return DefWindowProcA(h, m, w, l);
}

const char *plat_data_dir(void) {
    static char d[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, d, MAX_PATH); if (!n || n >= MAX_PATH) return "";
    while (n > 0 && d[n - 1] != '\\' && d[n - 1] != '/') n--;
    d[n] = 0; return d;
}

const char *plat_pick_rom(void) {
    static char path[MAX_PATH]; path[0] = 0;
    OPENFILENAMEA o; memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o; o.lpstrFilter = "ROMs NES (*.nes)\0*.nes\0Todos os arquivos\0*.*\0";
    o.lpstrFile = path; o.nMaxFile = MAX_PATH; o.lpstrTitle = APP_NAME ": escolha a sua ROM (so na primeira vez)";
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    return GetOpenFileNameA(&o) ? path : NULL;
}

int plat_init(int scale, int fullscreen) {
    SetProcessDPIAware();
    timeBeginPeriod(1);
    QueryPerformanceFrequency(&qpf); QueryPerformanceCounter(&next_t);
    { PCreateTimerEx ct = (PCreateTimerEx)GetProcAddress(GetModuleHandleA("kernel32.dll"), "CreateWaitableTimerExW");
      if (ct) htimer = ct(NULL, NULL, 0x2, 0x1F0003); }
    HINSTANCE hi = GetModuleHandleA(NULL);
    WNDCLASSA wc; memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wndproc; wc.hInstance = hi; wc.lpszClassName = APP_NAME;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    RegisterClassA(&wc);
    if (scale < 1) scale = 3;
    RECT r = {0, 0, 256 * scale, 240 * scale};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    hwnd = CreateWindowExA(0, APP_NAME, APP_NAME, WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                           r.right - r.left, r.bottom - r.top, NULL, NULL, hi, NULL);
    if (!hwnd) return 0;
    if (fullscreen) toggle_fullscreen();

    WAVEFORMATEX wf; memset(&wf, 0, sizeof wf);
    wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 1; wf.nSamplesPerSec = 44100; wf.wBitsPerSample = 16;
    wf.nBlockAlign = 2; wf.nAvgBytesPerSec = 44100 * 2;
    if (waveOutOpen(&hwo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
        for (int i = 0; i < NBUF; i++) {
            memset(&wh[i], 0, sizeof wh[i]); wh[i].lpData = (LPSTR)wbuf[i]; wh[i].dwBufferLength = 2;
            waveOutPrepareHeader(hwo, &wh[i], sizeof wh[i]);
        }
    } else hwo = NULL;

    HMODULE x = LoadLibraryA("xinput1_4.dll"); if (!x) x = LoadLibraryA("xinput1_3.dll"); if (!x) x = LoadLibraryA("xinput9_1_0.dll");
    if (x) xget = (XGetState)GetProcAddress(x, "XInputGetState");
    return 1;
}

void plat_audio(const int16_t *s, int n) {
    if (!hwo || n <= 0) return;
    if (n > 2048) n = 2048;
    WAVEHDR *h = &wh[wnext];
    if (h->dwFlags & WHDR_INQUEUE) return;
    memcpy(wbuf[wnext], s, n * 2); h->dwBufferLength = n * 2;
    waveOutWrite(hwo, h, sizeof *h);
    wnext = (wnext + 1) % NBUF;
}

static int queued(void) { int c = 0; for (int i = 0; i < NBUF; i++) if (wh[i].dwFlags & WHDR_INQUEUE) c++; return c; }

static void wait_until(LONGLONG deadline) {
    for (;;) {
        LARGE_INTEGER n; QueryPerformanceCounter(&n);
        LONGLONG remain = deadline - n.QuadPart;
        if (remain <= 0) return;
        LONGLONG us = remain * 1000000 / qpf.QuadPart;
        if (us > 2500) {
            if (htimer) {
                LARGE_INTEGER due; due.QuadPart = -(LONGLONG)((us - 2000) * 10);
                if (SetWaitableTimer(htimer, &due, 0, NULL, NULL, FALSE)) WaitForSingleObject(htimer, 100);
                else Sleep(1);
            } else Sleep((DWORD)((us - 2000) / 1000));
        } else YieldProcessor();
    }
}

void plat_wait(double hz) {
    LONGLONG ft = (LONGLONG)(qpf.QuadPart / hz), step = ft;
    if (hwo) { int q = queued(); step += ft * (q - 3) / 100; }
    next_t.QuadPart += step;
    LARGE_INTEGER n; QueryPerformanceCounter(&n);
    if (n.QuadPart > next_t.QuadPart + 3 * ft) next_t.QuadPart = n.QuadPart;
    else wait_until(next_t.QuadPart);
}

void plat_present(const u32 *img, int w, int h) {
    last_img = img; last_w = w; last_h = h;
    HDC dc = GetDC(hwnd); paint(dc); ReleaseDC(hwnd, dc);
}

void plat_poll(u8 *pad, int *hot, int *quit) {
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { if (msg.message == WM_QUIT) running = 0; TranslateMessage(&msg); DispatchMessageA(&msg); }
    *quit = !running; *hot = 0;
    XSTATE st; int ok = xread(&st); WORD b = ok ? st.btn : 0;
    u8 p = 0;
    if (GetForegroundWindow() == hwnd) {
        #define K(vk) (GetAsyncKeyState(vk) & 0x8000)
        for (int i = 0; i < 8; i++) if (km_key[i] && K(km_key[i])) p |= 1 << i;
        if (K(VK_F1)) *hot |= HOT_MENU;
        if (K(VK_LSHIFT)) *hot |= HOT_FF;
        #undef K
    }
    for (int i = 0; i < 8; i++) if (km_pad[i] && (b & km_pad[i])) p |= 1 << i;
    if (ok) {                                                  /* analogico esquerdo e gatilho: fixos */
        if (st.ly > 12000) p |= 0x10; if (st.ly < -12000) p |= 0x20;
        if (st.lx < -12000) p |= 0x40; if (st.lx > 12000) p |= 0x80;
        if ((b & 0x0100) && (b & 0x0200)) *hot |= HOT_MENU;    /* LB + RB abre o menu */
        if (st.rt > 128) *hot |= HOT_FF;
    }
    if ((p & 0x30) == 0x30) p &= ~0x30;
    if ((p & 0xC0) == 0xC0) p &= ~0xC0;
    *pad = p;
}

void plat_capture_mode(int on) { capturing = on; }

int plat_capture(int kind, int *code) {
    XSTATE st; WORD b = xread(&st) ? st.btn : 0;
    WORD newp = b & ~xpad_prev & 0xF3FF; xpad_prev = b;
    if (kind == 0) {
        if (GetAsyncKeyState(VK_ESCAPE) & 1) return 2;
        for (int vk = 8; vk < 255; vk++)
            if (vk != VK_ESCAPE && (GetAsyncKeyState(vk) & 1)) { *code = vk; return 1; }
        return 0;
    }
    for (int i = 0; i < 16; i++) if (newp & (1 << i)) { *code = 1 << i; return 1; }
    return 0;
}

void plat_default_keys(int *kb, int *pad) {
    static const int k[8] = {'X', 'Z', VK_RSHIFT, VK_RETURN, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT};
    static const int p[8] = {0x2000, 0x1000, 0x0020, 0x0010, 0x1, 0x2, 0x4, 0x8};   /* B/A/Back/Start/D-pad */
    for (int i = 0; i < 8; i++) { kb[i] = k[i]; pad[i] = p[i]; }
}

const char *plat_key_name(int c) {
    static char b[24];
    if (!c) return "-";
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) { b[0] = (char)c; b[1] = 0; return b; }
    switch (c) {
    case VK_UP: return "CIMA"; case VK_DOWN: return "BAIXO"; case VK_LEFT: return "ESQUERDA"; case VK_RIGHT: return "DIREITA";
    case VK_RETURN: return "ENTER"; case VK_SPACE: return "ESPAÇO"; case VK_TAB: return "TAB"; case VK_BACK: return "BACKSPACE";
    case VK_LSHIFT: return "SHIFT ESQ"; case VK_RSHIFT: return "SHIFT DIR";
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return "CTRL";
    case VK_MENU: return "ALT";
    }
    if (c >= VK_F1 && c <= VK_F12) { snprintf(b, sizeof b, "F%d", c - VK_F1 + 1); return b; }
    snprintf(b, sizeof b, "TECLA %d", c); return b;
}

const char *plat_pad_name(int c) {
    switch (c) {
    case 0: return "-"; case 0x1: return "CIMA"; case 0x2: return "BAIXO"; case 0x4: return "ESQUERDA"; case 0x8: return "DIREITA";
    case 0x10: return "START"; case 0x20: return "BACK"; case 0x40: return "L3"; case 0x80: return "R3";
    case 0x100: return "LB"; case 0x200: return "RB"; case 0x1000: return "A"; case 0x2000: return "B";
    case 0x4000: return "X"; case 0x8000: return "Y";
    }
    return "?";
}

void plat_quit(void) {
    if (hwo) { waveOutReset(hwo); for (int i = 0; i < NBUF; i++) waveOutUnprepareHeader(hwo, &wh[i], sizeof wh[i]); waveOutClose(hwo); }
    timeEndPeriod(1);
}
