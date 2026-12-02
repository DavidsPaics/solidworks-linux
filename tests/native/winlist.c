/* winlist.exe - list visible-or-not top-level windows with Win32 state (visible, iconic, rect).
 * Optional argument: substring of the window title to filter on.
 * Build: x86_64-w64-mingw32-gcc -O2 -o winlist.exe winlist.c -luser32 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static const char *filter;

static BOOL CALLBACK cb(HWND hwnd, LPARAM lp)
{
    char text[256] = "", cls[128] = "";
    RECT r;
    DWORD pid;
    GetWindowTextA(hwnd, text, sizeof(text));
    GetClassNameA(hwnd, cls, sizeof(cls));
    if (filter && !strstr(text, filter)) return TRUE;
    if (!filter && !text[0]) return TRUE;
    GetWindowRect(hwnd, &r);
    GetWindowThreadProcessId(hwnd, &pid);
    printf("%p pid %04lx vis %d iconic %d zoomed %d style %08lx ex %08lx rect (%ld,%ld)-(%ld,%ld) [%s] %s\n",
           hwnd, pid, IsWindowVisible(hwnd), IsIconic(hwnd), IsZoomed(hwnd),
           GetWindowLongA(hwnd, GWL_STYLE), GetWindowLongA(hwnd, GWL_EXSTYLE),
           r.left, r.top, r.right, r.bottom, cls, text);
    return TRUE;
}

int main(int argc, char **argv)
{
    filter = argc > 1 ? argv[1] : NULL;
    EnumWindows(cb, 0);
    return 0;
}
