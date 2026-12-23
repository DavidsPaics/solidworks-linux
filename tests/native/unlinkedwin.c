/*
 * unlinkedwin.exe: asking for the siblings of a window that is being destroyed must not hang the wineserver.
 *
 * Wine lists the children of a window in two steps: it asks for the first child, then for its siblings.
 * If another thread destroyed that child in between, the wineserver followed a list without an end. It
 * used a whole CPU core and answered nobody, so every program in the prefix hung. SOLIDWORKS did that
 * once while it closed: the window was gone, but the process stayed.
 *
 * In WM_NCDESTROY a window has already left its parent's list, so the test needs no second thread.
 * Without the fix it hangs together with the wineserver, so run it with a time limit and in a prefix
 * of its own, and end that wineserver afterwards. Exit 0 if all checks pass. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o unlinkedwin.exe unlinkedwin.c -luser32
 */
#include <windows.h>
#include <stdio.h>

typedef LONG (WINAPI *build_list_fn)(HDESK, HWND, BOOL, BOOL, ULONG, ULONG, HWND *, ULONG *);
static build_list_fn build_list;
static HWND parent, second;
static int failures, destroyed;

static void check(int ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    fflush(stdout);
    if (!ok) failures++;
}

static ULONG siblings(HWND hwnd, HWND *list)
{
    ULONG size = 0;
    if (build_list(0, hwnd, FALSE, TRUE, 0, 64, list, &size)) return 0;
    return size - 1;   /* the last entry is an end mark */
}

static LRESULT CALLBACK child_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCDESTROY && !destroyed)
    {
        HWND list[64];
        ULONG count;

        destroyed = 1;
        printf("asking for the windows behind a destroyed one\n");
        fflush(stdout);
        check(!FindWindowExW(parent, hwnd, NULL, NULL), "FindWindowEx finds nothing behind it");
        count = siblings(hwnd, list);
        check(count <= 1, "its list of siblings has an end");
        check(FindWindowExW(parent, NULL, NULL, NULL) == second, "the next window is the first one now");
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int main(void)
{
    WNDCLASSW wc = {0};
    HWND first, third, list[64];

    build_list = (build_list_fn)(void *)GetProcAddress(LoadLibraryW(L"win32u.dll"), "NtUserBuildHwndList");
    if (!build_list) { printf("no NtUserBuildHwndList\n"); return 2; }
    wc.lpfnWndProc = child_proc;
    wc.lpszClassName = L"unlinkedwin";
    RegisterClassW(&wc);
    parent = CreateWindowExW(0, L"STATIC", L"parent", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, 0, 0, 0, 0);
    third = CreateWindowExW(0, L"STATIC", L"3", WS_CHILD, 0, 0, 10, 10, parent, 0, 0, 0);
    second = CreateWindowExW(0, L"STATIC", L"2", WS_CHILD, 0, 0, 10, 10, parent, 0, 0, 0);
    first = CreateWindowExW(0, L"unlinkedwin", L"1", WS_CHILD, 0, 0, 10, 10, parent, 0, 0, 0);
    /* new children go to the top; make the order certain */
    SetWindowPos(second, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowPos(first, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    check(siblings(first, list) == 3 && list[0] == first && list[1] == second && list[2] == third, "three windows in order");
    check(FindWindowExW(parent, first, NULL, NULL) == second, "FindWindowEx finds the second behind the first");
    DestroyWindow(first);
    check(destroyed, "the first window was destroyed");
    check(siblings(second, list) == 2 && list[1] == third, "two windows are left");
    check(siblings(GetDesktopWindow(), list) >= 1 && list[0] == GetDesktopWindow(), "the desktop window is still listed");
    printf("%d failure(s)\n", failures);
    return failures != 0;
}
