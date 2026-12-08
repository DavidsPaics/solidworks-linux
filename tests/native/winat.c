/* winat.exe - print the window Wine finds at a screen point (WindowFromPoint), its ancestors,
 * and the window that currently has the mouse capture / focus in the GUI thread of the foreground
 * window. Coordinates are in the caller's DPI context (per-monitor aware: physical pixels).
 *   winat.exe X Y [X Y ...]
 * Build: x86_64-w64-mingw32-gcc -O2 -o winat.exe winat.c -luser32 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static void describe(const char *what, HWND hwnd)
{
    char cls[128] = "", text[128] = "";
    RECT r = {0};
    DWORD pid = 0, tid;
    if (!hwnd) { printf("  %-9s (none)\n", what); return; }
    GetClassNameA(hwnd, cls, sizeof(cls));
    GetWindowTextA(hwnd, text, sizeof(text));
    GetWindowRect(hwnd, &r);
    tid = GetWindowThreadProcessId(hwnd, &pid);
    printf("  %-9s %p tid %04lx vis %d style %08lx ex %08lx rect (%ld,%ld)-(%ld,%ld) [%s] %s\n", what, hwnd, tid,
           IsWindowVisible(hwnd), GetWindowLongA(hwnd, GWL_STYLE), GetWindowLongA(hwnd, GWL_EXSTYLE),
           r.left, r.top, r.right, r.bottom, cls, text);
}

int main(int argc, char **argv)
{
    GUITHREADINFO gti = { sizeof(gti) };
    HWND fg;
    int i;

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    for (i = 1; i + 1 < argc; i += 2)
    {
        POINT pt = { atoi(argv[i]), atoi(argv[i + 1]) };
        HWND hwnd = WindowFromPoint(pt), p;
        printf("point (%ld,%ld)\n", pt.x, pt.y);
        describe("window", hwnd);
        for (p = GetAncestor(hwnd, GA_PARENT); p && p != GetDesktopWindow(); p = GetAncestor(p, GA_PARENT))
            describe("parent", p);
    }
    fg = GetForegroundWindow();
    printf("foreground\n");
    describe("window", fg);
    if (fg && GetGUIThreadInfo(GetWindowThreadProcessId(fg, NULL), &gti))
    {
        describe("active", gti.hwndActive);
        describe("focus", gti.hwndFocus);
        describe("capture", gti.hwndCapture);
        printf("  flags %08lx\n", gti.flags);
    }
    return 0;
}
