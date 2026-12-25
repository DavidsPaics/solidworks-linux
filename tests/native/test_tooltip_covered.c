/* A tooltip that another window covers hides until the mouse has left the tool. On Windows the other window is simply
 * in front of it, but window managers keep the windows they manage below a tooltip: the list of SOLIDWORKS'
 * Appearances button was opened under the tooltip of the button.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_tooltip_covered.exe test_tooltip_covered.c -lcomctl32 -lgdi32
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>

#define DELAY 200

static HWND parent, tools[2], tip, under_mouse;
static WNDPROC old_tip_proc;
static int failed, x;

/* the tooltip asks here which window is below the mouse */
static LRESULT CALLBACK tip_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == TTM_WINDOWFROMPOINT) return (LRESULT)under_mouse;
    return CallWindowProcW(old_tip_proc, hwnd, msg, wparam, lparam);
}

static void wait(DWORD ms)
{
    DWORD end = GetTickCount() + ms, now;
    MSG msg;

    while ((int)(end - (now = GetTickCount())) > 0)
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, end - now, QS_ALLINPUT);
        while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
}

static void move(int tool)
{
    under_mouse = tools[tool];
    x = x % 40 + 3;
    SendMessageW(under_mouse, WM_MOUSEMOVE, 0, MAKELPARAM(x, 5));
    wait(DELAY * 3);
}

static void check(const char *what, BOOL expected)
{
    BOOL shown = IsWindowVisible(tip);

    if (shown != expected) failed = 1;
    printf("%s %s: %s\n", shown == expected ? "ok    " : "NOT OK", what, shown ? "shown" : "hidden");
    fflush(stdout);
}

/* opens a window like the list of the button; only the owner is topmost at first */
static HWND open_window(int left, int top)
{
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"Static", L"", WS_POPUP | WS_SYSMENU, left, top, 150, 120, parent, 0, 0, 0);

    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    wait(DELAY * 3);
    return hwnd;
}

int main(void)
{
    TTTOOLINFOW ti = {TTTOOLINFOW_V1_SIZE, TTF_IDISHWND | TTF_SUBCLASS};
    HWND window;
    RECT rect;
    int i;

    InitCommonControls();
    parent = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"Static", L"", WS_POPUP | WS_VISIBLE, 100, 100, 200, 60, 0, 0, 0, 0);
    tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                          CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, parent, 0, 0, 0);
    old_tip_proc = (WNDPROC)SetWindowLongPtrW(tip, GWLP_WNDPROC, (LONG_PTR)tip_proc);
    SendMessageW(tip, TTM_SETDELAYTIME, TTDT_INITIAL, DELAY);
    SendMessageW(tip, TTM_SETDELAYTIME, TTDT_RESHOW, DELAY);
    SendMessageW(tip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 20000);
    for (i = 0; i < 2; i++)
    {
        tools[i] = CreateWindowExW(0, L"Static", L"", WS_CHILD | WS_VISIBLE | SS_NOTIFY, i * 100, 0, 90, 50, parent, 0, 0, 0);
        ti.hwnd = parent;
        ti.uId = (UINT_PTR)tools[i];
        ti.lpszText = (WCHAR *)L"tooltip";
        SendMessageW(tip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    }

    move(0);
    check("mouse over a tool", TRUE);
    GetWindowRect(tip, &rect);
    window = open_window(rect.right + 200, rect.top);
    check("a window opened beside it", TRUE);
    DestroyWindow(window);
    window = open_window(rect.left - 20, rect.top - 5);
    check("a window opened over it", FALSE);
    move(0);
    check("mouse moved on over the same tool", FALSE);
    DestroyWindow(window);
    move(1);
    check("mouse moved to another tool", TRUE);
    GetWindowRect(tip, &rect);
    window = open_window(rect.right + 200, rect.top);
    SetWindowPos(window, tip, rect.left - 20, rect.top - 5, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    wait(DELAY * 3);
    check("a window right behind it", TRUE);

    DestroyWindow(parent);
    printf("%s\n", failed ? "FAILED" : "PASS");
    return failed;
}
