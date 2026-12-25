/*
 * The pointer moves quickly over a menu whose submenus take a while to open, as in SOLIDWORKS.
 * In the end, the entry under the pointer has to be selected.
 *
 * Wine's menu loop looked at a mouse movement, handled it, and then removed it from the queue. A movement that
 * happened meanwhile had taken its place there and was lost.
 *
 * Moves the pointer. Exit status 0 if everything is right.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o menumove.exe test_menu_move.c
 */
#include <stdio.h>
#include <windows.h>

static const struct { const char *name; int path[4], count; DWORD pause, opening; } tests[] =
{
    { "fast down",               { 0, 1, 3 },    3, 60,  250 },
    { "fast down, all entries",  { 0, 1, 2, 3 }, 4, 60,  250 },
    { "fast up",                 { 3, 2, 0 },    3, 60,  250 },
    { "fast, submenus open at once", { 0, 1, 2, 3 }, 4, 60, 0 },
    { "slow",                    { 0, 1, 2, 3 }, 4, 300, 100 },
};

static HWND owner;
static HMENU menu;
static int test, selected;

static LRESULT CALLBACK owner_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_MENUSELECT:
        if (HIWORD(wp) != 0xffff && (HMENU)lp == menu)
            selected = HIWORD(wp) & MF_POPUP ? LOWORD(wp) : LOWORD(wp) - 10;
        return 0;
    case WM_INITMENUPOPUP:
        if ((HMENU)wp != menu) Sleep(tests[test].opening);
        return 0;
    case WM_APP:
        EndMenu();
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static DWORD CALLBACK move_pointer(void *arg)
{
    RECT rect;
    int i;

    Sleep(300);
    for (i = 0; i < tests[test].count; i++)
    {
        GetMenuItemRect(NULL, menu, tests[test].path[i], &rect);
        SetCursorPos(rect.left + 30, (rect.top + rect.bottom) / 2);
        mouse_event(MOUSEEVENTF_MOVE, 1, 0, 0, 0);
        Sleep(tests[test].pause);
    }
    Sleep(900);
    PostMessageA(owner, WM_APP, 0, 0);
    return 0;
}

int main(void)
{
    WNDCLASSA wc = {0};
    int i, failures = 0;
    DWORD delay = 400;

    setvbuf(stdout, NULL, _IONBF, 0);
    wc.lpfnWndProc = owner_proc;
    wc.lpszClassName = "menu move test";
    RegisterClassA(&wc);
    owner = CreateWindowA(wc.lpszClassName, "", WS_POPUP, 0, 0, 10, 10, 0, 0, 0, NULL);
    ShowWindow(owner, SW_SHOW);
    SetForegroundWindow(owner);
    /* open submenus as soon as the pointer is on their entry */
    SystemParametersInfoA(SPI_GETMENUSHOWDELAY, 0, &delay, 0);
    SystemParametersInfoA(SPI_SETMENUSHOWDELAY, 0, NULL, 0);

    for (test = 0; test < (int)(sizeof(tests) / sizeof(tests[0])); test++)
    {
        int last = tests[test].path[tests[test].count - 1];
        HANDLE thread;
        MSG msg;

        menu = CreatePopupMenu();
        for (i = 0; i < 4; i++)
        {
            HMENU submenu;

            if (i == 0 || i == 3)
            {
                AppendMenuA(menu, MF_STRING, 10 + i, "an entry");
                continue;
            }
            submenu = CreatePopupMenu();
            AppendMenuA(submenu, MF_STRING, 100 + i, "an entry of a submenu");
            AppendMenuA(menu, MF_POPUP, (UINT_PTR)submenu, "a submenu");
        }
        selected = -1;
        SetCursorPos(700, 500);
        thread = CreateThread(NULL, 0, move_pointer, NULL, 0, NULL);
        TrackPopupMenu(menu, 0, 300, 200, 0, owner, NULL);
        WaitForSingleObject(thread, 5000);
        CloseHandle(thread);
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        DestroyMenu(menu);

        printf("%-4s %s: pointer on entry %d, selected %d\n", selected == last ? "ok" : "FAIL", tests[test].name, last, selected);
        if (selected != last) failures++;
    }
    SystemParametersInfoA(SPI_SETMENUSHOWDELAY, delay, NULL, 0);
    printf("%d failures\n", failures);
    return failures != 0;
}
