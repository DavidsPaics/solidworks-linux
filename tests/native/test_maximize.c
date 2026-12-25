/*
 * test_maximize.exe: windows of every kind can be maximized and restored.
 *
 * SOLIDWORKS removes the resize border of its main window while it is maximized. Window managers such as Openbox don't
 * maximize windows that can't be resized, so Wine must not say so at that moment. SOLIDWORKS also leaves two pixels
 * for a hidden taskbar. Openbox then makes the window cover the screen, Wine turns that into a full-screen window, and
 * when it is restored, Openbox first goes back to the maximized window. Tries several kinds of windows, several times.
 * Needs a window manager. Exit 0 if all is right. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o test_maximize.exe test_maximize.c -luser32 -lgdi32
 */
#include <stdio.h>
#include <windows.h>

static BOOL drops_border, leaves_gap;
static int checks, failures;

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_STYLECHANGING && drops_border && wp == (WPARAM)GWL_STYLE)
    {
        STYLESTRUCT *style = (STYLESTRUCT *)lp;
        if (style->styleNew & WS_MAXIMIZE) style->styleNew &= ~WS_THICKFRAME;
        else style->styleNew |= WS_THICKFRAME;
    }
    if (msg == WM_WINDOWPOSCHANGING && drops_border)
    {
        LONG style = GetWindowLongW(hwnd, GWL_STYLE);
        LONG want = style & WS_MAXIMIZE ? style & ~WS_THICKFRAME : style | WS_THICKFRAME;
        if (want != style) SetWindowLongW(hwnd, GWL_STYLE, want);
    }
    if (msg == WM_GETMINMAXINFO && leaves_gap)
    {
        MINMAXINFO *info = (MINMAXINFO *)lp;
        info->ptMaxPosition.x = info->ptMaxPosition.y = 0;
        info->ptMaxSize.x = GetSystemMetrics(SM_CXSCREEN);
        info->ptMaxSize.y = GetSystemMetrics(SM_CYSCREEN) - 2;
        return 0;
    }
    if (msg == WM_NCCALCSIZE && leaves_gap) return 0;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void pump(DWORD ms)
{
    DWORD start = GetTickCount();
    MSG msg;
    while (GetTickCount() - start < ms)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(5);
    }
}

static void check(BOOL ok, HWND hwnd, const char *name, int round, const char *what)
{
    RECT rect;
    GetWindowRect(hwnd, &rect);
    checks++;
    if (!ok) failures++;
    printf("%s: %s, round %d: %s, style %08lx, (%ld,%ld)-(%ld,%ld)\n", ok ? "ok" : "FAIL", name, round, what,
           GetWindowLongW(hwnd, GWL_STYLE), rect.left, rect.top, rect.right, rect.bottom);
}

static void test(const char *name, DWORD style, BOOL drops, BOOL gap)
{
    RECT normal, rect, work;
    HWND hwnd;
    int i;

    drops_border = drops;
    leaves_gap = gap;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    hwnd = CreateWindowW(L"maximize test", L"maximize test", style | WS_VISIBLE, 150, 120, 500, 300, 0, 0, 0, NULL);
    pump(500);
    GetWindowRect(hwnd, &normal);
    for (i = 1; i <= 3; i++)
    {
        ShowWindow(hwnd, SW_MAXIMIZE);
        pump(500);
        GetWindowRect(hwnd, &rect);
        check(IsZoomed(hwnd) && rect.right - rect.left >= work.right - work.left - 20 &&
              rect.bottom - rect.top >= (work.bottom - work.top) * 9 / 10, hwnd, name, i, "maximized");
        ShowWindow(hwnd, SW_RESTORE);
        pump(500);
        GetWindowRect(hwnd, &rect);
        check(!IsZoomed(hwnd) && rect.right - rect.left == normal.right - normal.left &&
              rect.bottom - rect.top == normal.bottom - normal.top, hwnd, name, i, "restored");
    }
    DestroyWindow(hwnd);
    pump(200);
}

int main(void)
{
    WNDCLASSW cls = {0};

    setvbuf(stdout, NULL, _IONBF, 0);
    cls.lpfnWndProc = window_proc;
    cls.hCursor = LoadCursorW(NULL, (const WCHAR *)IDC_ARROW);
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    cls.lpszClassName = L"maximize test";
    RegisterClassW(&cls);

    test("normal window", WS_OVERLAPPEDWINDOW, FALSE, FALSE);
    test("window without a border while maximized", WS_OVERLAPPEDWINDOW, TRUE, FALSE);
    test("borderless window without a border while maximized", WS_POPUP | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX |
         WS_MAXIMIZEBOX, TRUE, FALSE);
    test("borderless window with a gap for the taskbar", WS_POPUP | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX |
         WS_MAXIMIZEBOX, TRUE, TRUE);
    test("window of fixed size", WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX, FALSE, FALSE);

    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
