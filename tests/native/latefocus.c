/*
 * latefocus.exe: a small list that gives the focus back must not get it again from the window manager.
 *
 * While you type in SOLIDWORKS' Modify box, every key opens a small list: a captionless tool window
 * without an owner. It is activated when it is shown, and SOLIDWORKS sets the focus back to the input
 * field at once. The window manager activates new windows, too. If its report arrived after that, Wine
 * activated the list again. The input field lost the focus and SOLIDWORKS applied the first digit.
 *
 * The test does the same many times and counts how often the edit control loses the focus without a
 * reason. It needs a window manager, and the keyboard focus while it runs.
 * Exit 0 if that never happens. Usage: latefocus.exe [rounds]. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o latefocus.exe latefocus.c -lgdi32 -luser32
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static HWND edit;
static int quiet, lost, owned;   /* quiet: the program itself changes the focus */

static LRESULT CALLBACK main_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_COMMAND && HIWORD(wp) == EN_KILLFOCUS && !quiet) lost++;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;

    do
    {
        while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        Sleep(1);
    } while ((int)(GetTickCount() - end) < 0);
}

int main(int argc, char **argv)
{
    int i, bad = 0, foreign = 0, rounds = argc > 1 ? atoi(argv[1]) : 150;
    WNDCLASSW wc = {0};
    HWND win, list;

    wc.lpfnWndProc = main_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (WCHAR *)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"latefocus_main";
    RegisterClassW(&wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"latefocus_list";
    RegisterClassW(&wc);

    win = CreateWindowExW(0, L"latefocus_main", L"latefocus", WS_CAPTION | WS_SYSMENU | WS_VISIBLE, 300, 300, 300, 120, 0, 0, 0, 0);
    edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER, 10, 10, 200, 24, win, 0, 0, 0);
    quiet = 1;
    SetForegroundWindow(win);
    SetFocus(edit);
    pump(1000);
    if (GetForegroundWindow() != win || GetFocus() != edit) { printf("the window did not get the focus\n"); return 2; }
    quiet = 0;

    /* odd rounds: the list belongs to the window */
    for (i = 0; i < rounds; i++)
    {
        lost = 0;
        quiet = 1;
        list = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"latefocus_list", L"list", WS_POPUP | WS_BORDER,
                               320, 420, 196, 28, i % 2 ? win : 0, 0, 0, 0);
        ShowWindow(list, SW_SHOW);
        SetFocus(edit);
        quiet = 0;
        pump(20 + rand() % 120);
        if (lost || GetFocus() != edit)
        {
            if (GetForegroundWindow() != win && GetForegroundWindow() != list) foreign++;
            else { bad++; owned += i % 2; }
        }
        quiet = 1;
        SetForegroundWindow(win);
        SetFocus(edit);
        DestroyWindow(list);
        pump(30);
        quiet = 0;
    }
    printf("%d rounds: focus lost to the list %d times (%d of them with an owner)\n", rounds, bad, owned);
    if (foreign) printf("another program took the focus %d times, please run the test again\n", foreign);
    return bad ? 1 : foreign ? 2 : 0;
}
