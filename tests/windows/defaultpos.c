/*
 * defaultpos.exe: where do windows open that leave their position to Windows (CW_USEDEFAULT)?
 *
 * SOLIDWORKS' File > Share is a .NET window without a position. On Windows it opened at about 130,130, with
 * Wine it opened in the corner of the screen (issue #57, patch 0094). This program creates such windows in different ways and
 * prints their positions relative to the work area. They all stay hidden: with a default
 * position, y is the show mode, and 0 is SW_HIDE. It needs no mouse. Output: the console and defaultpos.log in the current folder.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o defaultpos.exe defaultpos.c -luser32 -lgdi32
 */
#define _WIN32_WINNT 0x0600
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>

static FILE *logfile;
static RECT work;

static void say(const char *format, ...)
{
    char text[512];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    fputs(text, stdout);
    if (logfile) { fputs(text, logfile); fflush(logfile); }
}

static HWND open_window(const char *name, DWORD style, int x, int y, int cx, int cy, HWND owner)
{
    HWND hwnd = CreateWindowExA(0, "swl_defpos", name, style, x, y, cx, cy, owner, NULL, GetModuleHandleA(NULL), NULL);
    RECT rect;

    GetWindowRect(hwnd, &rect);
    say("    %-34s at %ld,%ld size %ldx%ld\n", name, rect.left - work.left, rect.top - work.top,
        rect.right - rect.left, rect.bottom - rect.top);
    return hwnd;
}

static void series(const char *title, int count, DWORD style, int x, int y, int cx, int cy, HWND owner, BOOL keep)
{
    HWND hwnd[40];
    char name[40];
    int i;

    say("\n  %s\n", title);
    for (i = 0; i < count; i++)
    {
        sprintf(name, "%d", i + 1);
        hwnd[i] = open_window(name, style, x, y, cx, cy, owner);
        if (!keep) DestroyWindow(hwnd[i]);
    }
    if (keep) while (i--) DestroyWindow(hwnd[i]);
}

int main(void)
{
    static const struct { int id; const char *name; } metrics[] =
    {
        {SM_CYCAPTION, "SM_CYCAPTION"}, {SM_CXSIZE, "SM_CXSIZE"}, {SM_CYSIZE, "SM_CYSIZE"}, {SM_CXFRAME, "SM_CXFRAME"},
        {SM_CYFRAME, "SM_CYFRAME"}, {SM_CXPADDEDBORDER, "SM_CXPADDEDBORDER"}, {SM_CYSMCAPTION, "SM_CYSMCAPTION"},
        {SM_CXMIN, "SM_CXMIN"}, {SM_CMONITORS, "SM_CMONITORS"},
    };
    WNDCLASSA class = {0, DefWindowProcA, 0, 0, GetModuleHandleA(NULL), 0, 0, (HBRUSH)(COLOR_BTNFACE + 1), 0, "swl_defpos"};
    const DWORD style = WS_OVERLAPPEDWINDOW;
    const int def = CW_USEDEFAULT;
    unsigned int i;
    HWND frame;
    HDC dc;

    logfile = fopen("defaultpos.log", "w");
    RegisterClassA(&class);
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
    dc = GetDC(NULL);
    say("work area %ld,%ld to %ld,%ld, dpi %d\n", work.left, work.top, work.right, work.bottom, GetDeviceCaps(dc, LOGPIXELSY));
    ReleaseDC(NULL, dc);
    for (i = 0; i < sizeof(metrics) / sizeof(metrics[0]); i++) say("%s %d  ", metrics[i].name, GetSystemMetrics(metrics[i].id));
    say("\n");

    series("hidden, 816x739, all kept open", 14, style, def, 0, 816, 739, NULL, TRUE);
    series("hidden, 816x739, each closed at once", 4, style, def, 0, 816, 739, NULL, FALSE);
    series("hidden, 300x200", 14, style, def, 0, 300, 200, NULL, FALSE);
    series("hidden, default position and size", 4, style, def, 0, def, 0, NULL, FALSE);
    series("hidden, given position, default size", 2, style, 40, 60, def, 0, NULL, FALSE);
    series("hidden, larger than the screen", 2, style, def, 0, work.right + 200, work.bottom + 200, NULL, FALSE);
    series("caption without a frame to resize", 3, WS_CAPTION | WS_SYSMENU, def, 0, 400, 300, NULL, FALSE);
    series("WS_POPUP with a caption", 2, WS_POPUP | WS_CAPTION | WS_SYSMENU, def, 0, 400, 300, NULL, FALSE);
    series("y given as SW_SHOWNA", 2, style, def, SW_SHOWNA, 400, 300, NULL, FALSE);

    say("\n  an owner at 200,150 of the work area\n");
    frame = open_window("owner", style, work.left + 200, work.top + 150, 900, 600, NULL);
    series("hidden, owned", 4, style, def, 0, 816, 739, frame, FALSE);
    ShowWindow(frame, SW_SHOWNA);
    series("with WS_VISIBLE, owned by a visible window", 3, style | WS_VISIBLE, def, 0, 500, 300, frame, FALSE);
    DestroyWindow(frame);
    series("hidden again", 2, style, def, 0, 300, 200, NULL, FALSE);
    return 0;
}
