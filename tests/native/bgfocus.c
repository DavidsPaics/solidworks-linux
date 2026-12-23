/*
 * bgfocus.exe: an input field that takes the focus back while another program comes to the front.
 *
 * SOLIDWORKS' number field for lines and rectangles calls SetFocus on itself in WM_KILLFOCUS. On Windows
 * that works in the background too: the program remembers the field, and has it focused when the user
 * comes back. Wine refused the call, so the focus went to the graphics area, the sketch stayed in
 * "Locked Focus" and Esc did nothing (issue 82).
 *
 * The test starts itself a second time as the other program. It needs a desktop where it may come to
 * the front. It prints all messages about focus and activation. Exit 0 if all checks pass. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o bgfocus.exe bgfocus.c -luser32
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static HWND frame, edit;
static WNDPROC edit_proc;
static BOOL take_back;
static int failures;

static const char *name(HWND hwnd)
{
    static char text[4][32];
    static int i;

    if (!hwnd) return "none";
    if (hwnd == frame) return "frame";
    if (hwnd == edit) return "edit";
    i = (i + 1) % 4;
    sprintf(text[i], "other %p", (void *)hwnd);
    return text[i];
}

static void state(const char *when)
{
    printf("   %s: focus %s, active %s, foreground %s\n", when, name(GetFocus()), name(GetActiveWindow()), name(GetForegroundWindow()));
}

static void check(BOOL ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) failures++;
}

static void log_message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_ACTIVATE: printf("  %s WM_ACTIVATE %d, other window %s\n", name(hwnd), LOWORD(wp), name((HWND)lp)); break;
    case WM_NCACTIVATE: printf("  %s WM_NCACTIVATE %d\n", name(hwnd), (int)wp); break;
    case WM_ACTIVATEAPP: printf("  %s WM_ACTIVATEAPP %d\n", name(hwnd), (int)wp); break;
    case WM_SETFOCUS: printf("  %s WM_SETFOCUS from %s\n", name(hwnd), name((HWND)wp)); break;
    case WM_KILLFOCUS: printf("  %s WM_KILLFOCUS to %s\n", name(hwnd), name((HWND)wp)); break;
    }
}

static LRESULT CALLBACK new_edit_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT ret;

    log_message(hwnd, msg, wp, lp);
    ret = CallWindowProcW(edit_proc, hwnd, msg, wp, lp);
    if (msg == WM_KILLFOCUS && take_back)
    {
        HWND previous;
        state("before SetFocus(edit)");
        SetLastError(0);
        previous = SetFocus(hwnd);
        printf("   SetFocus(edit) returned %s, error %lu\n", name(previous), GetLastError());
        state("after SetFocus(edit)");
    }
    return ret;
}

static LRESULT CALLBACK frame_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    log_message(hwnd, msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;

    while ((int)(end - GetTickCount()) > 0)
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT);
        while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
}

/* the other program: comes to the front, stays there for a second and gives the front back */
static int other_program(HWND back)
{
    HWND hwnd = CreateWindowExW(0, L"STATIC", L"bgfocus other", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 500, 100, 300, 200, 0, 0, 0, 0);

    SetForegroundWindow(hwnd);
    pump(1000);
    SetForegroundWindow(back);
    pump(500);
    return 0;
}

static void run(BOOL grab)
{
    WCHAR path[MAX_PATH], cmd[MAX_PATH + 40];
    STARTUPINFOW si = {sizeof(si)};
    PROCESS_INFORMATION pi;

    printf("\n=== the field %s\n", grab ? "takes the focus back" : "lets the focus go");
    SetFocus(edit);
    state("start");
    take_back = grab;
    GetModuleFileNameW(NULL, path, MAX_PATH);
    swprintf(cmd, MAX_PATH + 40, L"\"%ls\" other %llu", path, (unsigned long long)(ULONG_PTR)frame);
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { failures++; return; }
    AllowSetForegroundWindow(pi.dwProcessId);
    WaitForInputIdle(pi.hProcess, 3000);
    pump(700);
    state("in the background");
    if (GetForegroundWindow() == frame) printf("the other program did not come to the front, the result says nothing\n");
    if (grab)
    {
        check(GetFocus() == edit, "in the background the field has the focus of its program");
        check(GetActiveWindow() == frame, "in the background the window is the active one of its program");
    }
    pump(1000);
    state("back");
    check(GetForegroundWindow() == frame, "the window is in front again");
    if (grab) check(GetFocus() == edit, "after coming back the field has the focus");
    take_back = FALSE;
    WaitForSingleObject(pi.hProcess, 3000);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
}

int main(int argc, char **argv)
{
    WNDCLASSW wc = {0};

    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 2) return other_program((HWND)(ULONG_PTR)strtoull(argv[2], NULL, 10));
    wc.lpfnWndProc = frame_proc;
    wc.lpszClassName = L"bgfocus";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
    frame = CreateWindowExW(0, L"bgfocus", L"bgfocus", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 300, 200, 0, 0, 0, 0);
    edit = CreateWindowExW(0, L"EDIT", L"36.55", WS_CHILD | WS_VISIBLE | WS_BORDER, 20, 20, 100, 24, frame, 0, 0, 0);
    edit_proc = (WNDPROC)SetWindowLongPtrW(edit, GWLP_WNDPROC, (LONG_PTR)new_edit_proc);
    SetForegroundWindow(frame);
    pump(500);
    run(FALSE);
    run(TRUE);
    printf("\n%d failure(s)\n", failures);
    return failures != 0;
}
