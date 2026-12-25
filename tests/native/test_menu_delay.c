/*
 * When do submenus open and close while the pointer moves over a menu?
 *
 * Windows highlights the entry under the pointer at once, but waits for the menu show delay (400 ms) before it
 * closes the open submenu and opens the next one. That's why you can move diagonally into a submenu.
 * The expected results are those of Windows 11 (build 26300).
 *
 * Moves the pointer and clicks. Exit status 0 if everything is right.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o menudelay.exe test_menu_delay.c
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#define OUTSIDE  -1
#define CLICK    1000
#define KEY(vk)  (2000 + (vk))

/* The menu has the entries 0 to 4, of which 1, 2 and 4 have a submenu. Steps: go to an entry, to entry n of
 * submenu 1 (100 + n), outside, click, or press a key; then wait for a time in ms.
 *
 * sel = the program is told that an entry is selected, "~" = it happened more than 250 ms after the step */
static const struct { const char *name; int steps[5][2]; const char *expect; } tests[] =
{
    { "diagonally into the submenu", { {1, 800}, {2, 60}, {3, 60}, {103, 700} }, "sel1 ~open1 | sel2 | sel3 | sel1 sub103 |" },
    { "to another submenu", { {1, 800}, {2, 800} }, "sel1 ~open1 | sel2 ~close1 ~sel2 ~open2 |" },
    { "to an entry without submenu", { {1, 800}, {3, 800} }, "sel1 ~open1 | sel3 ~close1 ~sel3 |" },
    { "quickly over submenus", { {1, 60}, {2, 60}, {3, 700} }, "sel1 | sel2 | sel3 |" },
    { "out of the menu, submenu open", { {1, 800}, {OUTSIDE, 700} }, "sel1 ~open1 | |" },
    { "out of the menu before it opens", { {1, 60}, {OUTSIDE, 700} }, "sel1 | |" },
    { "from a submenu to the next", { {1, 800}, {103, 100}, {2, 800} }, "sel1 ~open1 | sub103 | sel2 ~close1 ~sel2 ~open2 |" },
    { "click doesn't wait", { {1, 60}, {CLICK, 200} }, "sel1 | open1 |" },
    { "click, another submenu open", { {1, 800}, {2, 60}, {CLICK, 200} }, "sel1 ~open1 | sel2 | close1 sel2 open2 |" },
    { "Right doesn't wait", { {1, 60}, {KEY(VK_RIGHT), 200} }, "sel1 | open1 sub100 |" },
    { "Down goes into the open submenu", { {1, 800}, {2, 60}, {KEY(VK_DOWN), 700} }, "sel1 ~open1 | sel2 | sel1 sub100 |" },
};

static HWND owner;
static HMENU menu, submenus[5];
static int test;
static DWORD step_start;
static char events[500];
static CRITICAL_SECTION cs;

static void add(const char *format, int n)
{
    size_t len;

    EnterCriticalSection(&cs);
    len = strlen(events);
    if (*format != '|' && GetTickCount() - step_start > 250) events[len++] = '~';
    snprintf(events + len, sizeof(events) - len, format, n);
    LeaveCriticalSection(&cs);
}

static LRESULT CALLBACK owner_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    int i;

    switch (msg)
    {
    case WM_MENUSELECT:
        if (HIWORD(wp) == 0xffff || !lp) return 0;
        if ((HMENU)lp != menu) add("sub%d ", LOWORD(wp));
        else if ((HIWORD(wp) & MF_HILITE)) add("sel%d ", HIWORD(wp) & MF_POPUP ? LOWORD(wp) : LOWORD(wp) - 10);
        return 0;
    case WM_INITMENUPOPUP:
    case WM_UNINITMENUPOPUP:
        for (i = 0; i < 5; i++)
            if (submenus[i] && submenus[i] == (HMENU)wp) add(msg == WM_INITMENUPOPUP ? "open%d " : "close%d ", i);
        return 0;
    case WM_APP:
        EndMenu();
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void do_step(int step)
{
    RECT rect;

    if (step >= KEY(0))
    {
        keybd_event(step - KEY(0), 0, 0, 0);
        keybd_event(step - KEY(0), 0, KEYEVENTF_KEYUP, 0);
    }
    else if (step == CLICK)
    {
        mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
        Sleep(30);
        mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    }
    else
    {
        if (step == OUTSIDE) SetRect(&rect, 900, 600, 900, 600);
        else GetMenuItemRect(NULL, step >= 100 ? submenus[1] : menu, step % 100, &rect);
        SetCursorPos((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2);
        mouse_event(MOUSEEVENTF_MOVE, 1, 0, 0, 0);
    }
}

static DWORD CALLBACK move_pointer(void *arg)
{
    int i;

    Sleep(200);
    events[0] = 0;
    for (i = 0; i < 5 && tests[test].steps[i][1]; i++)
    {
        step_start = GetTickCount();
        do_step(tests[test].steps[i][0]);
        Sleep(tests[test].steps[i][1]);
        add("| ", 0);
    }
    PostMessageA(owner, WM_APP, 0, 0);
    return 0;
}

/* SOLIDWORKS ends the menu in a hook when you press Left, then opens the previous one */
static LRESULT CALLBACK end_menu_hook(int code, WPARAM wp, LPARAM lp)
{
    const MSG *msg = (const MSG *)lp;

    if (code == MSGF_MENU && msg->message == WM_KEYDOWN && msg->wParam == VK_LEFT) EndMenu();
    return 0;
}

static DWORD CALLBACK press_left(void *arg)
{
    Sleep(200);
    do_step(KEY(VK_LEFT));
    Sleep(300);
    PostMessageA(owner, WM_APP, 0, 0);
    return 0;
}

/* The key must not be left over for the next menu */
static BOOL test_ended_by_hook(void)
{
    HHOOK hook = SetWindowsHookExA(WH_MSGFILTER, end_menu_hook, NULL, GetCurrentThreadId());
    HANDLE thread;
    BOOL left_over;
    MSG msg;

    menu = CreatePopupMenu();
    AppendMenuA(menu, MF_STRING, 10, "an entry");
    SetCursorPos(900, 600);
    thread = CreateThread(NULL, 0, press_left, NULL, 0, NULL);
    TrackPopupMenu(menu, 0, 300, 200, 0, owner, NULL);
    left_over = PeekMessageA(&msg, 0, WM_KEYDOWN, WM_KEYDOWN, PM_REMOVE);
    WaitForSingleObject(thread, 5000);
    CloseHandle(thread);
    UnhookWindowsHookEx(hook);
    while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
    DestroyMenu(menu);
    printf("%-4s menu ended by a hook: the key is %s\n", left_over ? "FAIL" : "ok", left_over ? "still in the queue" : "gone");
    return !left_over;
}

int main(void)
{
    WNDCLASSA wc = {0};
    int i, k, failures = 0;
    DWORD delay = 0;

    setvbuf(stdout, NULL, _IONBF, 0);
    InitializeCriticalSection(&cs);
    SystemParametersInfoA(SPI_GETMENUSHOWDELAY, 0, &delay, 0);
    SystemParametersInfoA(SPI_SETMENUSHOWDELAY, 400, NULL, 0);
    wc.lpfnWndProc = owner_proc;
    wc.lpszClassName = "menu delay test";
    RegisterClassA(&wc);
    owner = CreateWindowA(wc.lpszClassName, "", WS_POPUP, 0, 0, 10, 10, 0, 0, 0, NULL);
    ShowWindow(owner, SW_SHOW);
    SetForegroundWindow(owner);

    for (test = 0; test < (int)(sizeof(tests) / sizeof(tests[0])); test++)
    {
        char result[500];
        HANDLE thread;
        BOOL ok;
        MSG msg;

        menu = CreatePopupMenu();
        for (i = 0; i < 5; i++)
        {
            submenus[i] = NULL;
            if (i == 0 || i == 3)
            {
                AppendMenuA(menu, MF_STRING, 10 + i, "an entry without submenu");
                continue;
            }
            submenus[i] = CreatePopupMenu();
            for (k = 0; k < 6; k++) AppendMenuA(submenus[i], MF_STRING, i * 100 + k, "an entry of a submenu");
            AppendMenuA(menu, MF_POPUP, (UINT_PTR)submenus[i], "an entry with a submenu");
        }
        SetCursorPos(900, 600);
        thread = CreateThread(NULL, 0, move_pointer, NULL, 0, NULL);
        TrackPopupMenu(menu, 0, 300, 200, 0, owner, NULL);
        WaitForSingleObject(thread, 9000);
        CloseHandle(thread);
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        DestroyMenu(menu);

        /* what happens after the last step is the end of the menu */
        strcpy(result, events);
        if (strrchr(result, '|')) strrchr(result, '|')[1] = 0;
        ok = !strcmp(result, tests[test].expect);
        printf("%-4s %s: %s\n", ok ? "ok" : "FAIL", tests[test].name, result);
        if (!ok)
        {
            printf("     expected: %s\n", tests[test].expect);
            failures++;
        }
    }
    if (!test_ended_by_hook()) failures++;
    SystemParametersInfoA(SPI_SETMENUSHOWDELAY, delay, NULL, 0);
    printf("%d failures\n", failures);
    return failures != 0;
}
