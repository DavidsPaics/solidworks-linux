/* cliphold.exe - check patch 0016 (OpenClipboard waits for Wine's clipboard bridge).
 *
 *   cliphold.exe
 *
 * A second thread opens the clipboard from a window of class "__wine_clipboard_manager" (as Wine's
 * bridge in explorer.exe does) and holds it for 300 ms; the main thread calls OpenClipboard and
 * reports whether it succeeded and how long it took. Then the same with another class, which must
 * fail at once, as on Windows. Expected with the patch: "bridge: ok after ~300 ms", "other: failed
 * after 0 ms".
 * Build: x86_64-w64-mingw32-gcc -O2 -o cliphold.exe cliphold.c -luser32 */
#include <windows.h>
#include <stdio.h>

static const char *holder_class;
static HANDLE opened;

static DWORD WINAPI holder(void *arg)
{
    WNDCLASSA wc = {0};
    HWND hwnd;
    wc.lpfnWndProc = DefWindowProcA;
    wc.lpszClassName = holder_class;
    RegisterClassA(&wc);
    hwnd = CreateWindowA(holder_class, "", 0, 0, 0, 1, 1, HWND_MESSAGE, 0, 0, 0);
    if (!OpenClipboard(hwnd)) { printf("holder could not open the clipboard\n"); SetEvent(opened); return 1; }
    SetEvent(opened);
    Sleep(300);
    CloseClipboard();
    DestroyWindow(hwnd);
    return 0;
}

static void run(const char *cls, const char *label)
{
    HANDLE t;
    DWORD start;
    BOOL ok;

    holder_class = cls;
    opened = CreateEventA(NULL, FALSE, FALSE, NULL);
    t = CreateThread(NULL, 0, holder, NULL, 0, NULL);
    WaitForSingleObject(opened, INFINITE);
    start = GetTickCount();
    ok = OpenClipboard(NULL);
    printf("%s: %s after %lu ms\n", label, ok ? "ok" : "failed", GetTickCount() - start);
    if (ok) CloseClipboard();
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    CloseHandle(opened);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    run("__wine_clipboard_manager", "bridge");
    run("cliphold_other_class", "other");
    return 0;
}
