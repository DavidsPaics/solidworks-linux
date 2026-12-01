/* focusmon.exe - print Win32 foreground/active/focus/capture windows whenever they change.
 * Runs inside the same Wine prefix as the application under test.
 * Build: x86_64-w64-mingw32-gcc -O2 -o focusmon.exe focusmon.c -luser32 */
#include <windows.h>
#include <stdio.h>

static void describe(HWND hwnd, char *buf, size_t size)
{
    char cls[64] = "", text[64] = "";
    if (!hwnd) { snprintf(buf, size, "-"); return; }
    GetClassNameA(hwnd, cls, sizeof(cls));
    GetWindowTextA(hwnd, text, sizeof(text));
    snprintf(buf, size, "%p[%s|%s]", hwnd, cls, text);
}

int main(int argc, char **argv)
{
    char last[1024] = "", cur[1024];
    DWORD start = GetTickCount(), ms = argc > 1 ? (DWORD)atoi(argv[1]) : 60000;
    int once = argc > 1 && !strcmp(argv[1], "once");
    if (once) ms = 1000;
    setvbuf(stdout, NULL, _IONBF, 0);
    while (GetTickCount() - start < ms)
    {
        HWND fg = GetForegroundWindow();
        GUITHREADINFO gi = { sizeof(gi) };
        char a[256], b[256], c[256], d[256];
        GetGUIThreadInfo(fg ? GetWindowThreadProcessId(fg, NULL) : 0, &gi);
        describe(fg, a, sizeof(a));
        describe(gi.hwndActive, b, sizeof(b));
        describe(gi.hwndFocus, c, sizeof(c));
        describe(gi.hwndCapture, d, sizeof(d));
        snprintf(cur, sizeof(cur), "fg=%s active=%s focus=%s capture=%s", a, b, c, d);
        if (once) { printf("%s\n", cur); return 0; }
        if (strcmp(cur, last))
        {
            printf("%6lu %s\n", GetTickCount() - start, cur);
            strcpy(last, cur);
        }
        Sleep(5);
    }
    return 0;
}
