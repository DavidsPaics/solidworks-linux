/*
 * test_frame_position.exe: Wine knows where the window manager really put a window.
 *
 * Moves and resizes windows in one step, also to places where the window manager doesn't want them, then looks on the
 * screen for the window's colour and compares that with GetWindowRect. Needs a window manager with frames, for example
 * Openbox: it resizes the window first and moves the frame afterwards. If Wine misses the second step, clicks land in
 * the wrong place. Exit 0 if all is right. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o test_frame_position.exe test_frame_position.c -luser32 -lgdi32
 */
#include <stdio.h>
#include <windows.h>

#define COLOUR RGB(200, 30, 90)

static BOOL own_caption;
static int checks, failures;

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCALCSIZE && own_caption) return 0;
    if (msg == WM_PAINT)
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        HBRUSH brush = CreateSolidBrush(COLOUR);
        RECT rect;
        GetClientRect(hwnd, &rect);
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
        EndPaint(hwnd, &ps);
        return 0;
    }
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

/* the first pixel of the window's colour in a row or column through its middle */
static int first_pixel(HDC screen, int fixed, int limit, BOOL column)
{
    int i;
    for (i = 0; i < limit; i++)
        if (GetPixel(screen, column ? fixed : i, column ? i : fixed) == COLOUR) return i;
    return -1;
}

static void check(HWND hwnd, const char *name)
{
    int width = GetSystemMetrics(SM_CXSCREEN), height = GetSystemMetrics(SM_CYSCREEN), x, y;
    POINT origin = {0, 0};
    HDC screen;
    RECT rect;

    pump(500);
    ClientToScreen(hwnd, &origin);
    GetClientRect(hwnd, &rect);
    screen = GetDC(NULL);
    y = first_pixel(screen, max(0, origin.x) + 150, height, TRUE);
    x = first_pixel(screen, max(0, origin.y) + 150, width, FALSE);
    ReleaseDC(NULL, screen);
    checks++;
    if (x != max(0, origin.x) || y != max(0, origin.y))
    {
        failures++;
        printf("FAILED %s: Wine has the window at %ld,%ld, on the screen it is at %d,%d\n", name, origin.x, origin.y, x, y);
    }
    else printf("ok %s: at %d,%d, %ldx%ld\n", name, x, y, rect.right, rect.bottom);
    fflush(stdout);
}

static void test_window(const char *kind, DWORD style)
{
    int width = GetSystemMetrics(SM_CXSCREEN), height = GetSystemMetrics(SM_CYSCREEN), i;
    const struct { const char *name; int x, y, cx, cy; } steps[] =
    {
        {"moved", 300, 200, 500, 400},
        {"moved and larger", 100, 90, 700, 500},
        {"moved and smaller", 350, 260, 400, 350},
        {"moved, wider and lower", 40, 300, 900, 320},
        {"lower than the screen allows", 0, 95, width, height - 2},
        {"smaller again", 200, 150, 450, 380},
        {"across the right edge", width - 300, 120, 600, 420},
        {"back to the corner", 0, 0, 640, 480},
    };
    char name[128];
    HWND hwnd = CreateWindowExW(0, L"swl_frame_position", L"SWL frame position", style, 200, 150, 500, 400, NULL, NULL, NULL, NULL);

    ShowWindow(hwnd, SW_SHOWNORMAL);
    sprintf(name, "%s, first shown", kind);
    check(hwnd, name);
    for (i = 0; i < (int)(sizeof(steps) / sizeof(steps[0])); i++)
    {
        SetWindowPos(hwnd, 0, steps[i].x, steps[i].y, steps[i].cx, steps[i].cy, SWP_NOZORDER | SWP_NOACTIVATE);
        sprintf(name, "%s, %s", kind, steps[i].name);
        check(hwnd, name);
    }
    DestroyWindow(hwnd);
    pump(200);
}

int main(void)
{
    WNDCLASSW cls = {0};

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    cls.lpfnWndProc = window_proc;
    cls.hCursor = LoadCursorW(NULL, (const WCHAR *)IDC_ARROW);
    cls.lpszClassName = L"swl_frame_position";
    RegisterClassW(&cls);

    own_caption = TRUE;
    test_window("own title bar", WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME | WS_CLIPSIBLINGS);
    own_caption = FALSE;
    test_window("normal window", WS_OVERLAPPEDWINDOW);

    printf("frame position: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
