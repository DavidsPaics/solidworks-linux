/*
 * menuclip.exe: does the mouse still work after a context menu was closed in a window that covers the whole screen?
 *
 * Wine keeps the pointer inside such a window with an invisible X11 window on top ("fullscreen clipping"). The menu
 * took over its pointer grab and released it at the end, but the invisible window stayed and swallowed all input.
 *
 * Wine starts this when the window becomes active again, so a small dialog is opened and closed first.
 *
 * Shows a full-screen window and prints the clicks and menus that arrive. Click, right-click, press Esc and
 * click again: the last clicks must be counted too.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o menuclip.exe menuclip.c -luser32
 */
#include <windows.h>
#include <stdio.h>

static int clicks, menus;

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_LBUTTONDOWN) clicks++;
    if (msg == WM_RBUTTONUP)
    {
        HMENU menu = CreatePopupMenu();
        POINT pt;

        AppendMenuA(menu, MF_STRING, 1, "Close this menu with Esc");
        GetCursorPos(&pt);
        TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
        DestroyMenu(menu);
        menus++;
    }
    return DefWindowProcA(hwnd, msg, wparam, lparam);
}

int main(int argc, char **argv)
{
    WNDCLASSA class = {0, proc, 0, 0, GetModuleHandleA(NULL), 0, LoadCursorA(NULL, (LPCSTR)IDC_ARROW),
                       (HBRUSH)(COLOR_APPWORKSPACE + 1), 0, "swl_menuclip"};
    int seconds = argc > 1 ? atoi(argv[1]) : 12, last_clicks = 0, last_menus = 0;
    DWORD start = GetTickCount();
    HWND hwnd, dialog = NULL;
    int step = 0;
    MSG msg;

    SetProcessDPIAware();
    RegisterClassA(&class);
    hwnd = CreateWindowA("swl_menuclip", "menuclip", WS_POPUP | WS_VISIBLE, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                         GetSystemMetrics(SM_CYSCREEN), NULL, NULL, class.hInstance, NULL);
    SetForegroundWindow(hwnd);
    while (GetTickCount() - start < seconds * 1000)
    {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
        if (clicks != last_clicks || menus != last_menus)
        {
            printf("clicks %d, closed menus %d\n", clicks, menus); fflush(stdout);
            last_clicks = clicks; last_menus = menus;
        }
        if (step == 0 && GetTickCount() - start > 1500)
        {
            dialog = CreateWindowA("swl_menuclip", "dialog", WS_POPUPWINDOW | WS_CAPTION | WS_VISIBLE, 100, 100, 300, 200,
                                   hwnd, NULL, class.hInstance, NULL);
            step++;
        }
        if (step == 1 && GetTickCount() - start > 2200)
        {
            DestroyWindow(dialog);
            printf("ready\n"); fflush(stdout);
            step++;
        }
        Sleep(10);
    }
    return 0;
}
