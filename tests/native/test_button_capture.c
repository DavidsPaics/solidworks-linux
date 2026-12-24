/*
 * test_button_capture.exe [v6]: a button works when it has the mouse capture before it is pressed.
 *
 * Windows sends WM_CAPTURECHANGED also when a window sets the capture that it already has. The buttons at the top of
 * SOLIDWORKS's PropertyManager take the capture when the mouse is over them, and release it when they get that
 * message. A click must still arrive. With "v6" it uses the buttons of Common Controls 6, as SOLIDWORKS does.
 * Expected values measured on Windows 11. Exit 0 if all is as on Windows. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o test_button_capture.exe test_button_capture.c -luser32
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

enum second_capture { NEVER, BEFORE_PRESS, AFTER_PRESS };

static HWND button;
static WNDPROC button_proc;
static BOOL release_on_change;
static int clicks, repeated, failures;

static LRESULT CALLBACK parent_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_COMMAND && HIWORD(wparam) == BN_CLICKED) clicks++;
    return DefWindowProcA(hwnd, msg, wparam, lparam);
}

static LRESULT CALLBACK watch_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_CAPTURECHANGED && (HWND)lparam == hwnd)
    {
        repeated++;
        if (release_on_change) ReleaseCapture();
    }
    return CallWindowProcA(button_proc, hwnd, msg, wparam, lparam);
}

static void activate_v6(void)
{
    static const char manifest[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" "
        "version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
        "</dependentAssembly></dependency></assembly>";
    char path[MAX_PATH];
    ACTCTXA ctx = {0};
    ULONG_PTR cookie;
    DWORD written;
    HANDLE file, actctx;

    ctx.cbSize = sizeof ctx;
    GetTempPathA(sizeof path, path);
    strcat(path, "test_button_capture.manifest");
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, manifest, sizeof manifest - 1, &written, NULL);
    CloseHandle(file);
    ctx.lpSource = path;
    actctx = CreateActCtxA(&ctx);
    if (actctx == INVALID_HANDLE_VALUE || !ActivateActCtx(actctx, &cookie) || !LoadLibraryA("comctl32.dll"))
    {
        printf("FAIL: no Common Controls 6\n");
        failures++;
    }
    DeleteFileA(path);
}

static void press(const char *what, enum second_capture when, BOOL release, int want_clicks)
{
    int want_repeated = when != NEVER, ok;

    clicks = repeated = 0;
    release_on_change = release;
    if (when == BEFORE_PRESS) SetCapture(button);
    SendMessageA(button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(5, 5));
    if (when == AFTER_PRESS) SetCapture(button);
    SendMessageA(button, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(6, 5));
    SendMessageA(button, WM_LBUTTONUP, 0, MAKELPARAM(6, 5));
    ok = repeated == want_repeated && (want_clicks < 0 || clicks == want_clicks);
    if (!ok) failures++;
    printf("%s: %s%s: WM_CAPTURECHANGED for itself %d (wanted %d), clicks %d", ok ? "ok  " : "FAIL", what,
           release ? ", released" : "", repeated, want_repeated, clicks);
    if (want_clicks >= 0) printf(" (wanted %d)", want_clicks);
    printf("\n");
    if (GetCapture()) ReleaseCapture();
}

int main(int argc, char **argv)
{
    WNDCLASSA class = {0};
    HWND parent;

    if (argc > 1 && !strcmp(argv[1], "v6")) activate_v6();
    class.lpfnWndProc = parent_proc;
    class.hInstance = GetModuleHandleA(NULL);
    class.lpszClassName = "button capture";
    RegisterClassA(&class);
    parent = CreateWindowExA(WS_EX_NOACTIVATE, class.lpszClassName, "", WS_POPUP | WS_VISIBLE, 0, 0, 120, 60, 0, 0, 0, NULL);
    button = CreateWindowExA(0, "button", "button", WS_CHILD | WS_VISIBLE, 5, 5, 80, 25, parent, 0, 0, NULL);
    button_proc = (WNDPROC)SetWindowLongPtrA(button, GWLP_WNDPROC, (LONG_PTR)watch_proc);

    press("plain press", NEVER, FALSE, 1);
    press("capture before the press", BEFORE_PRESS, FALSE, 1);
    press("capture before the press", BEFORE_PRESS, TRUE, 1);
    /* Windows cancels the press here, Wine only does if the capture is released */
    press("capture after the press", AFTER_PRESS, FALSE, -1);
    press("capture after the press", AFTER_PRESS, TRUE, 0);
    printf("%d failures\n", failures);
    return failures != 0;
}
