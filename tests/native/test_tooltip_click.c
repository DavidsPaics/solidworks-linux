/* A click on a tool hides its tooltip, and one that is still waiting must not appear on top of the menu or window
 * that the click opened. It only comes back after the mouse has left the tool.
 *
 * The windows are on a desktop of their own that is never shown, and the mouse messages are only sent to them.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_tooltip_click.exe test_tooltip_click.c -lcomctl32 -lgdi32
 */
#include <windows.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <stdio.h>

#define DELAY 300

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
}

static void leave(void)
{
    under_mouse = parent;
    SendMessageW(parent, WM_MOUSEMOVE, 0, MAKELPARAM(150, 55));
}

static void press(UINT down)
{
    SendMessageW(under_mouse, down, 0, MAKELPARAM(x, 5));
}

static void create(void)
{
    TTTOOLINFOW ti = {TTTOOLINFOW_V1_SIZE, TTF_IDISHWND | TTF_SUBCLASS};
    int i;

    parent = CreateWindowExW(0, L"Static", L"", WS_POPUP | WS_VISIBLE, 100, 100, 200, 60, 0, 0, 0, 0);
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
}

static void destroy(void)
{
    DestroyWindow(tip);
    DestroyWindow(parent);
    wait(20);
}

static void check(const char *what, BOOL expected)
{
    BOOL shown = IsWindowVisible(tip);

    if (shown != expected) failed = 1;
    printf("%s %s: %s\n", shown == expected ? "ok    " : "NOT OK", what, shown ? "shown" : "hidden");
}

/* Windows refuses GetCursorPos on a desktop that is not shown, and then the tooltip never appears. */
static BOOL WINAPI simulated_cursor(POINT *pos)
{
    pos->x = under_mouse == parent ? 150 : x;
    pos->y = under_mouse == parent ? 55 : 5;
    MapWindowPoints(under_mouse, NULL, pos, 1);
    return TRUE;
}

/* makes GetCursorPos of this process jump to simulated_cursor (x86_64 only) */
static void replace_cursor(void)
{
    BYTE code[12] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0}; /* mov rax, address; jmp rax */
    void *func = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetCursorPos"), *to = (void *)simulated_cursor;
    DWORD old;

    memcpy(code + 2, &to, sizeof(to));
    if (!VirtualProtect(func, sizeof(code), PAGE_EXECUTE_READWRITE, &old)) return;
    memcpy(func, code, sizeof(code));
    VirtualProtect(func, sizeof(code), old, &old);
    FlushInstructionCache(GetCurrentProcess(), func, sizeof(code));
}

/* common controls 5.82 of Windows doesn't notice that the mouse left the tools */
static BOOL notices_leaving(void)
{
    HRESULT (CALLBACK *get_version)(DLLVERSIONINFO *) = (void *)GetProcAddress(GetModuleHandleW(L"comctl32.dll"), "DllGetVersion");
    DLLVERSIONINFO info = {sizeof(info)};

    if (GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version")) return TRUE;
    return !get_version || get_version(&info) || info.dwMajorVersion >= 6;
}

static DWORD WINAPI run(void *arg)
{
    static const struct { UINT down, up; const char *name; } buttons[] =
    {
        {WM_LBUTTONDOWN, WM_LBUTTONUP, "left"},
        {WM_RBUTTONDOWN, WM_RBUTTONUP, "right"},
        {WM_MBUTTONDOWN, WM_MBUTTONUP, "middle"},
    };
    POINT pos;
    int i;

    SetThreadDesktop(arg);
    if (!GetCursorPos(&pos)) replace_cursor();
    InitCommonControls();
    for (i = 0; i < 3; i++)
    {
        printf("%s button\n", buttons[i].name);

        create();
        move(0);
        wait(DELAY / 3);
        check("before the delay is over", FALSE);
        wait(DELAY * 2);
        check("after the delay", TRUE);
        press(buttons[i].down);
        check("pressed while it is shown", FALSE);
        wait(DELAY * 3);
        check("still pressed, after the delay", FALSE);
        press(buttons[i].up);
        wait(DELAY * 3);
        check("released, after the delay", FALSE);
        move(0);
        wait(DELAY * 3);
        check("mouse moved on over the same tool", FALSE);
        move(1);
        wait(DELAY * 3);
        check("mouse moved to another tool", TRUE);
        destroy();

        create();
        move(0);
        wait(DELAY / 3);
        press(buttons[i].down);
        wait(DELAY * 3);
        check("pressed before it is shown", FALSE);
        move(0);
        wait(DELAY * 3);
        check("mouse moved while pressed", FALSE);
        press(buttons[i].up);
        wait(DELAY * 3);
        check("released", FALSE);
        move(0);
        wait(DELAY * 3);
        check("mouse moved on over the same tool", FALSE);
        move(1);
        wait(DELAY * 3);
        check("mouse moved to another tool", TRUE);
        move(0);
        wait(DELAY * 3);
        check("mouse moved back", TRUE);
        press(buttons[i].down);
        press(buttons[i].up);
        leave();
        wait(DELAY * 3);
        move(0);
        wait(DELAY * 3);
        check("clicked, mouse left the tools and came back", notices_leaving());
        destroy();

        create();
        move(0);
        wait(DELAY / 3);
        press(buttons[i].up);
        wait(DELAY * 3);
        check("only released before it is shown", TRUE);
        destroy();
    }
    return 0;
}

int main(void)
{
    HDESK desk = CreateDesktopW(L"swl tooltips", NULL, NULL, 0, GENERIC_ALL, NULL);
    HANDLE thread;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (!desk)
    {
        printf("NOT OK no desktop: %lu\n", GetLastError());
        return 1;
    }
    thread = CreateThread(NULL, 0, run, desk, 0, NULL);
    if (WaitForSingleObject(thread, 120000)) { printf("NOT OK it hangs\n"); return 1; }
    return failed;
}
