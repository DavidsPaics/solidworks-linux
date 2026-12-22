/*
 * inputux.exe: small input differences from Windows.
 *
 *  - Ctrl+Backspace (WM_CHAR 0x7f) in a comctl32 v6 edit control deletes the word left of the caret.
 *    Windows 10 (1809) and later do this; Wine ignored it.
 *  - WM_MOUSEHWHEEL carries screen coordinates, like WM_MOUSEWHEEL. Wine converted them to client
 *    coordinates, and turned the message into an unrelated one over a window's non-client area.
 *  - A real Ctrl+Backspace key press produces that character, also with NumLock on. Wine's X11 driver
 *    produced a plain backspace, which edit controls ignore while Ctrl is down.
 * Opens a small window for a moment and moves the mouse pointer to it. Exit 0 when all checks pass.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o inputux.exe inputux.c -luser32
 */
#include <windows.h>
#include <stdio.h>

static int failures, wheels, others;
static LPARAM wheel_pos;
static void check(int ok, const char *what) { printf("%s: %s\n", ok ? "ok" : "FAIL", what); if (!ok) failures++; }

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_MOUSEHWHEEL) { wheels++; wheel_pos = lp; return 0; }
    if (msg == WM_NCHITTEST) /* the lower part of the client area acts as a title bar */
    {
        POINT pt = {(short)LOWORD(lp), (short)HIWORD(lp)};
        ScreenToClient(hwnd, &pt);
        if (pt.y >= 110) return HTCAPTION;
    }
    if (msg == WM_MOUSEHWHEEL + WM_NCMOUSEMOVE - WM_MOUSEMOVE) others++;
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;
    while (GetTickCount() < end)
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
        Sleep(5);
    }
}

static void wheel_at(int x, int y, const char *what)
{
    INPUT in = {INPUT_MOUSE};
    char text[128];

    SetCursorPos(x, y);
    pump(150);
    wheels = 0;
    in.mi.dwFlags = MOUSEEVENTF_HWHEEL;
    in.mi.mouseData = WHEEL_DELTA;
    SendInput(1, &in, sizeof(in));
    pump(200);
    printf("   %d message(s), position %d,%d, pointer %d,%d\n", wheels, (short)LOWORD(wheel_pos), (short)HIWORD(wheel_pos), x, y);
    snprintf(text, sizeof(text), "WM_MOUSEHWHEEL %s has screen coordinates", what);
    check(wheels == 1 && (short)LOWORD(wheel_pos) == x && (short)HIWORD(wheel_pos) == y, text);
}

static void test_edit(HWND parent)
{
    static const char manifest[] = "<assembly xmlns='urn:schemas-microsoft-com:asm.v1' manifestVersion='1.0'><dependency><dependentAssembly>"
        "<assemblyIdentity type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' "
        "publicKeyToken='6595b64144ccf1df' language='*'/></dependentAssembly></dependency></assembly>";
    char path[MAX_PATH], text[64];
    ACTCTXA ctx = {sizeof(ctx)};
    ULONG_PTR cookie;
    DWORD n;
    HANDLE file, act;
    HWND edit;

    GetTempPathA(MAX_PATH, path);
    strcat(path, "inputux.manifest");
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, manifest, sizeof(manifest) - 1, &n, NULL);
    CloseHandle(file);
    ctx.lpSource = path;
    act = CreateActCtxA(&ctx);
    ActivateActCtx(act, &cookie);
    LoadLibraryA("comctl32.dll");
    edit = CreateWindowA("Edit", "12.5 + width", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 200, 25, parent, 0, 0, NULL);
    SendMessageA(edit, EM_SETSEL, 12, 12);
    SendMessageA(edit, WM_CHAR, 0x7f, 0);
    GetWindowTextA(edit, text, sizeof(text));
    printf("   after Ctrl+Backspace: '%s'\n", text);
    check(!strcmp(text, "12.5 + "), "Ctrl+Backspace deletes the previous word");
    SetForegroundWindow(parent);
    SetFocus(edit);
    pump(200);
    if (GetFocus() == edit && GetForegroundWindow() == parent)
    {
        INPUT in[4] = {{0}};
        int i, num;
        for (num = 0; num < 2; num++)
        {
            SetWindowTextA(edit, "12.5 + width");
            SendMessageA(edit, EM_SETSEL, 12, 12);
            for (i = 0; i < 4; i++)
            {
                in[i].type = INPUT_KEYBOARD;
                in[i].ki.wVk = i == 0 || i == 3 ? VK_CONTROL : VK_BACK;
                in[i].ki.wScan = i == 0 || i == 3 ? 0x1d : 0x0e;
                in[i].ki.dwFlags = i >= 2 ? KEYEVENTF_KEYUP : 0;
            }
            SendInput(4, in, sizeof(in[0]));
            pump(200);
            GetWindowTextA(edit, text, sizeof(text));
            printf("   key press, NumLock %s: '%s'\n", GetKeyState(VK_NUMLOCK) & 1 ? "on" : "off", text);
            check(!strcmp(text, "12.5 + "), "the Ctrl+Backspace key works");
            keybd_event(VK_NUMLOCK, 0x45, KEYEVENTF_EXTENDEDKEY, 0); /* toggled twice in all */
            keybd_event(VK_NUMLOCK, 0x45, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0);
            pump(100);
        }
    }
    else printf("   skipped the key press: the window did not get the focus\n");
    SetWindowTextA(edit, "12.5 + ");
    SendMessageA(edit, EM_SETSEL, 0, 4);
    SendMessageA(edit, WM_CHAR, 0x7f, 0);
    GetWindowTextA(edit, text, sizeof(text));
    check(!strcmp(text, " + "), "Ctrl+Backspace deletes a selection");
    SendMessageA(edit, WM_UNDO, 0, 0);
    GetWindowTextA(edit, text, sizeof(text));
    check(!strcmp(text, "12.5 + "), "undo restores it");
    SendMessageA(edit, EM_SETREADONLY, TRUE, 0);
    SendMessageA(edit, EM_SETSEL, 4, 4);
    SendMessageA(edit, WM_CHAR, 0x7f, 0);
    GetWindowTextA(edit, text, sizeof(text));
    check(!strcmp(text, "12.5 + "), "a read-only control is not changed");
    DestroyWindow(edit);
    DeactivateActCtx(0, cookie);
    ReleaseActCtx(act);
    DeleteFileA(path);
}

int main(void)
{
    WNDCLASSA cls = {0, proc, 0, 0, GetModuleHandleA(NULL), 0, LoadCursorA(0, (LPCSTR)IDC_ARROW), (HBRUSH)(COLOR_WINDOW + 1), 0, "inputux"};
    POINT old;
    RECT r;
    HWND hwnd;

    GetCursorPos(&old);
    RegisterClassA(&cls);
    hwnd = CreateWindowExA(WS_EX_TOPMOST, "inputux", "inputux", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300, 200, 320, 200, 0, 0, 0, NULL);
    test_edit(hwnd);
    pump(400);
    GetWindowRect(hwnd, &r);
    wheel_at(r.left + 160, r.top + 100, "in the client area");
    wheel_at(r.left + 160, r.bottom - 15, "over a caption area");
    check(!others, "no other message instead of WM_MOUSEHWHEEL");
    SetCursorPos(old.x, old.y);
    printf("%s\n", failures ? "FAIL" : "all checks passed");
    return !!failures;
}
