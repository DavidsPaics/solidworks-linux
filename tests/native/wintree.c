/* GetWindow must agree with the Z-order that the window manager reports, after any change and from
 * any process (patch 0064 reads the links from shared memory).
 *   x86_64-w64-mingw32-gcc -O2 -o wintree.exe wintree.c -luser32
 *   wintree.exe [rounds]      prints the number of differences and the time of one GetWindow call */
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

#define COUNT 60
static HWND wins[COUNT], list[4096];
static int count, bad;
static HWND filter;

static BOOL CALLBACK collect(HWND hwnd, LPARAM lp)
{
    if (GetAncestor(hwnd, GA_PARENT) == filter && count < 4096) list[count++] = hwnd;
    return TRUE;
}

static void fail(const char *what, HWND hwnd, HWND got, HWND expected)
{
    if (bad++ < 10) printf("%s of %p: %p, expected %p\n", what, (void *)hwnd, (void *)got, (void *)expected);
}

static void same(const char *what, UINT rel, HWND hwnd, HWND expected)
{
    HWND got = GetWindow(hwnd, rel);
    if (got != expected) fail(what, hwnd, got, expected);
}

/* compare the children of one window with the list from EnumChildWindows */
static void check(HWND parent)
{
    int i;
    count = 0; filter = parent;
    EnumChildWindows(parent, collect, 0);
    same("GW_CHILD", GW_CHILD, parent, count ? list[0] : NULL);
    for (i = 0; i < count; i++)
    {
        same("GW_HWNDNEXT", GW_HWNDNEXT, list[i], i + 1 < count ? list[i + 1] : NULL);
        same("GW_HWNDPREV", GW_HWNDPREV, list[i], i ? list[i - 1] : NULL);
        same("GW_HWNDFIRST", GW_HWNDFIRST, list[i], list[0]);
        same("GW_HWNDLAST", GW_HWNDLAST, list[i], list[count - 1]);
    }
}

static BOOL CALLBACK check_tree(HWND hwnd, LPARAM lp) { HWND *all = (HWND *)lp; int n = (int)(INT_PTR)all[0];
    if (n < 4000) { all[n + 1] = hwnd; all[0] = (HWND)(INT_PTR)(n + 1); } return TRUE; }

static void check_all(HWND root)
{
    static HWND all[4096];
    int i;
    all[0] = 0;
    EnumChildWindows(root, check_tree, (LPARAM)all);
    check(root);
    for (i = 1; i <= (int)(INT_PTR)all[0]; i++) check(all[i]);
}

static volatile LONG stop, walked;
static DWORD WINAPI walker(void *root)      /* walks the tree while another thread changes it */
{
    while (!stop)
    {
        HWND hwnd = GetWindow(root, GW_CHILD); int depth = 0;
        while (hwnd && depth++ < 1000) { GetWindow(hwnd, GW_CHILD); hwnd = GetWindow(hwnd, GW_HWNDNEXT); }
        InterlockedIncrement(&walked);
    }
    return 0;
}

int main(int argc, char **argv)
{
    int i, r, rounds = argc > 1 ? atoi(argv[1]) : 3000, top_checks = 0;
    char cmd[MAX_PATH + 40], path[MAX_PATH];
    LARGE_INTEGER f, a, b;
    HANDLE thread;
    HWND root, top[2];

    if (argc > 2 && !strcmp(argv[1], "child"))
    {
        check_all((HWND)(UINT_PTR)strtoull(argv[2], NULL, 16));
        return bad ? 1 : 0;
    }
    srand(1);
    root = CreateWindowA("static", "root", WS_OVERLAPPEDWINDOW, 0, 0, 300, 300, 0, 0, 0, NULL);
    thread = CreateThread(NULL, 0, walker, root, 0, NULL);
    for (r = 0; r < rounds; r++)
    {
        int k = rand() % COUNT, o = rand() % COUNT;
        HWND other = wins[o] && IsWindow(wins[o]) ? wins[o] : NULL;
        if (!wins[k] || !IsWindow(wins[k]))
            wins[k] = CreateWindowA("static", "", WS_CHILD | (rand() % 2 ? WS_VISIBLE : 0), 0, 0, 9, 9,
                                    other && rand() % 2 ? other : root, 0, 0, NULL);
        else switch (rand() % 6)
        {
        case 0: DestroyWindow(wins[k]); break;
        case 1: SetParent(wins[k], other && other != wins[k] && !IsChild(wins[k], other) ? other : root); break;
        case 2: SetWindowPos(wins[k], HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); break;
        case 3: SetWindowPos(wins[k], HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); break;
        case 4: SetWindowPos(wins[k], other && other != wins[k] && GetParent(other) == GetParent(wins[k]) ? other : HWND_TOP,
                             0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); break;
        case 5: SetWindowPos(wins[k], rand() % 2 ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); break;
        }
        if (r % 10 == 0) check_all(root);
    }
    check_all(root);
    printf("%d changes, %d differences in this process\n", rounds, bad);
    stop = 1; WaitForSingleObject(thread, INFINITE);
    printf("another thread walked the windows %ld times meanwhile\n", (long)walked);

    /* top-level windows, topmost and not */
    for (i = 0; i < 2; i++) top[i] = CreateWindowExA(i ? WS_EX_TOPMOST : 0, "static", "", WS_POPUP, 0, 0, 9, 9, 0, 0, 0, NULL);
    for (i = 0; i < 40; i++)
    {
        SetWindowPos(top[i % 2], i % 3 ? HWND_TOP : HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        r = bad; check(GetDesktopWindow()); top_checks += bad - r;
    }
    printf("top-level windows: %d differences\n", top_checks);

    GetModuleFileNameA(NULL, path, sizeof(path));
    sprintf(cmd, "\"%s\" child %llx", path, (unsigned long long)(UINT_PTR)root);
    {
        STARTUPINFOA si = { sizeof(si) }; PROCESS_INFORMATION pi; DWORD code = 99;
        if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        {
            while (MsgWaitForMultipleObjects(1, &pi.hProcess, FALSE, INFINITE, QS_ALLINPUT) == 1)
            { MSG msg; while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg); }
            GetExitCodeProcess(pi.hProcess, &code);
        }
        printf("another process: %s\n", code ? "DIFFERENT" : "the same");
        if (code) bad++;
    }
    SetLastError(0);
    if (GetWindow((HWND)0xdead0, GW_HWNDNEXT) || GetLastError() != ERROR_INVALID_WINDOW_HANDLE)
    { printf("invalid window: error %lu\n", GetLastError()); bad++; }
    if (GetWindow(root, 77) || GetWindow(GetDesktopWindow(), GW_HWNDNEXT)) { printf("wrong result for a bad request\n"); bad++; }

    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    for (i = 0; i < 100000; i++) GetWindow(root, GW_CHILD);
    QueryPerformanceCounter(&b);
    printf("one GetWindow call: %.0f ns\n", (b.QuadPart - a.QuadPart) * 1e9 / f.QuadPart / i);
    printf(bad ? "FAILED\n" : "ok\n");
    return bad ? 1 : 0;
}
