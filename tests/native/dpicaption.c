/* dpicaption.exe - reproduce the "double title bar": a per-monitor DPI aware process that
 * creates a top-level window from a DPI-unaware thread context (as SOLIDWORKS does for some
 * dialogs). With the bug, a strip of Wine's own caption shows under the window manager's.
 * Build: x86_64-w64-mingw32-gcc -O2 -o dpicaption.exe dpicaption.c -luser32 -lgdi32
 * Usage: dpicaption.exe [unaware|aware]  (default unaware) */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT)
    {
        PAINTSTRUCT ps; RECT rc;
        HDC hdc = BeginPaint(hwnd, &ps);
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, GetStockObject(WHITE_BRUSH));
        DrawTextA(hdc, "client area", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcA(hwnd, msg, wp, lp);
}

int main(int argc, char **argv)
{
    WNDCLASSA wc = {0};
    MSG msg;
    BOOL unaware = argc < 2 || !strcmp(argv[1], "unaware");
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (unaware) SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.lpszClassName = "dpicaption";
    RegisterClassA(&wc);
    HWND hwnd = CreateWindowA("dpicaption", unaware ? "dpicaption unaware" : "dpicaption aware",
                  WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 200, 400, 300, NULL, NULL, wc.hInstance, NULL);
    {
        RECT wr, cr, adj = {0};
        UINT dpi = GetDpiForWindow(hwnd);
        GetWindowRect(hwnd, &wr); GetClientRect(hwnd, &cr);
        MapWindowPoints(hwnd, NULL, (POINT *)&cr, 2);
        AdjustWindowRectExForDpi(&adj, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
        printf("dpi window %u system %u; caption(sysmetrics) %d; window top %ld client top %ld (nc %ld); adjust(dpi) top %ld\n",
               dpi, GetDpiForSystem(), GetSystemMetricsForDpi(SM_CYCAPTION, dpi), wr.top, cr.top, cr.top - wr.top, -adj.top);
        fflush(stdout);
    }
    while (GetMessageA(&msg, NULL, 0, 0)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
    return 0;
}
