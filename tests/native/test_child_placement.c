/* Does SetWindowPlacement move the positions of a child window, as it does for windows outside the screen?
 *
 * SOLIDWORKS restores the maximized document window with its own placement, at (-4,-36) in its parent window. If the
 * position becomes (0,0), the title bar of the document shows and everything in it is 36 pixels too low (patch 0141).
 *
 * x86_64-w64-mingw32-gcc -municode -O2 -o test_child_placement.exe test_child_placement.c -luser32
 * With the argument -v it prints what happens.
 */
#include <windows.h>
#include <stdio.h>

static int failures, count, verbose;

static void show(const char *what, HWND hwnd, HWND parent)
{
    WINDOWPLACEMENT wp = {sizeof(wp)};
    RECT r;
    if (!verbose) return;
    GetWindowPlacement(hwnd, &wp);
    GetWindowRect(hwnd, &r);
    if (parent) MapWindowPoints(NULL, parent, (POINT *)&r, 2);
    printf("  %-34s show %u flags %u min (%ld,%ld) max (%ld,%ld) normal (%ld,%ld)-(%ld,%ld); window (%ld,%ld)-(%ld,%ld)\n", what,
           wp.showCmd, wp.flags, wp.ptMinPosition.x, wp.ptMinPosition.y, wp.ptMaxPosition.x, wp.ptMaxPosition.y,
           wp.rcNormalPosition.left, wp.rcNormalPosition.top, wp.rcNormalPosition.right, wp.rcNormalPosition.bottom,
           r.left, r.top, r.right, r.bottom);
}

static void check(int ok, const char *what)
{
    count++;
    if (ok) return;
    failures++;
    printf("NOT OK %s\n", what);
}

static void set(HWND hwnd, UINT cmd, UINT flags, int minx, int miny, int maxx, int maxy, int l, int t, int r, int b)
{
    WINDOWPLACEMENT wp = {sizeof(wp)};
    wp.showCmd = cmd; wp.flags = flags;
    wp.ptMinPosition.x = minx; wp.ptMinPosition.y = miny;
    wp.ptMaxPosition.x = maxx; wp.ptMaxPosition.y = maxy;
    SetRect(&wp.rcNormalPosition, l, t, r, b);
    SetWindowPlacement(hwnd, &wp);
}

static int max_at(HWND hwnd, int x, int y)
{
    WINDOWPLACEMENT wp = {sizeof(wp)};
    GetWindowPlacement(hwnd, &wp);
    return wp.ptMaxPosition.x == x && wp.ptMaxPosition.y == y;
}

static int window_at(HWND hwnd, HWND parent, int x, int y)
{
    RECT r;
    GetWindowRect(hwnd, &r);
    MapWindowPoints(NULL, parent, (POINT *)&r, 2);
    return r.left == x && r.top == y;
}

static int normal_is(HWND hwnd, int l, int t, int r, int b)
{
    WINDOWPLACEMENT wp = {sizeof(wp)};
    RECT want = {l, t, r, b};
    GetWindowPlacement(hwnd, &wp);
    return EqualRect(&wp.rcNormalPosition, &want);
}

static void test(DWORD exstyle, const char *name)
{
    HWND top, child, mdi;
    CLIENTCREATESTRUCT ccs = {NULL, 100};
    WINDOWPLACEMENT wp = {sizeof(wp)};
    int mx, my;

    if (verbose) printf("%s\n", name);
    top = CreateWindowExW(0, L"static", L"top", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300, 200, 700, 500, NULL, NULL, NULL, NULL);
    mdi = exstyle ? CreateWindowExW(0, L"MDICLIENT", NULL, WS_CHILD | WS_VISIBLE, 0, 0, 600, 400, top, NULL, NULL, &ccs) : top;
    if (exstyle)
    {
        MDICREATESTRUCTW cs = {L"static_mdi", L"child", NULL, 0, 0, 200, 150, WS_VISIBLE};
        WNDCLASSW wc = {0};
        wc.lpfnWndProc = DefMDIChildProcW; wc.lpszClassName = L"static_mdi";
        RegisterClassW(&wc);
        child = (HWND)SendMessageW(mdi, WM_MDICREATE, 0, (LPARAM)&cs);
    }
    else child = CreateWindowExW(0, L"static", L"child", WS_CHILD | WS_VISIBLE | WS_OVERLAPPEDWINDOW, 0, 0, 200, 150, top, NULL, NULL, NULL);
    show("created", child, mdi);

    ShowWindow(child, SW_SHOWMAXIMIZED);
    show("maximized", child, mdi);
    GetWindowPlacement(child, &wp);
    mx = wp.ptMaxPosition.x; my = wp.ptMaxPosition.y;
    check(mx < 0 && my < 0 && window_at(child, mdi, mx, my), "the maximized window begins outside its parent");

    /* what SOLIDWORKS does: its own placement again */
    SetWindowPlacement(child, &wp);
    show("the same placement again", child, mdi);
    check(max_at(child, mx, my), "the maximized position stays");
    check(window_at(child, mdi, mx, my), "the maximized window stays in its place");

    set(child, SW_SHOWMAXIMIZED, 0, -1, -1, -20, -30, 10, 10, 210, 160);
    show("maximized at -20,-30", child, mdi);
    set(child, SW_SHOWMAXIMIZED, 0, -1, -1, -300, -300, 10, 10, 210, 160);
    show("maximized at -300,-300", child, mdi);

    ShowWindow(child, SW_SHOWNORMAL);
    show("normal", child, mdi);
    set(child, SW_SHOWNORMAL, 0, -1, -1, -1, -1, -250, -170, -50, -20);
    show("normal at -250,-170", child, mdi);
    check(normal_is(child, -250, -170, -50, -20), "the normal position may be outside the parent");
    check(window_at(child, mdi, -250, -170), "the window moves outside the parent");
    set(child, SW_SHOWNORMAL, 0, -1, -1, -1, -1, 9000, 8000, 9200, 8150);
    show("normal at 9000,8000", child, mdi);
    check(normal_is(child, 9000, 8000, 9200, 8150), "the normal position may be far away");

    set(child, SW_SHOWMAXIMIZED, 0, -1, -1, -40, -50, 10, 10, 210, 160);
    show("from normal to maximized -40,-50", child, mdi);
    ShowWindow(child, SW_SHOWNORMAL);
    set(child, SW_SHOWMINIMIZED, WPF_SETMINPOSITION, -60, -70, -1, -1, 10, 10, 210, 160);
    show("minimized at -60,-70", child, mdi);
    ShowWindow(child, SW_SHOWNORMAL);
    show("restored", child, mdi);

    DestroyWindow(top);
}

int wmain(int argc, WCHAR **argv)
{
    HWND top;

    verbose = argc > 1;
    test(0, "child window");
    test(1, "MDI child window");
    if (verbose)
    {
        printf("top-level window, for comparison\n");
        top = CreateWindowExW(0, L"static", L"top", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300, 200, 700, 500, NULL, NULL, NULL, NULL);
        set(top, SW_SHOWNORMAL, 0, -1, -1, -1, -1, -900, -700, -700, -550);
        show("normal at -900,-700", top, NULL);
        set(top, SW_SHOWNORMAL, 0, -1, -1, -300, -300, 300, 200, 500, 350);
        show("max at -300,-300", top, NULL);
        ShowWindow(top, SW_SHOWMAXIMIZED);
        show("maximized", top, NULL);
        DestroyWindow(top);
    }
    printf("%d checks, %d failures\n", count, failures);
    return failures != 0;
}
