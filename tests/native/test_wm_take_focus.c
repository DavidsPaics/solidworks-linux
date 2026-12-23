/* Test windows for the Openbox WM_TAKE_FOCUS regression. */
#include <windows.h>
#include <stdio.h>

static LRESULT CALLBACK focus_window_proc(HWND window, UINT message, WPARAM key, LPARAM param)
{
    if (message == WM_KEYDOWN && key == VK_F8)
    {
        SetForegroundWindow(FindWindowW(NULL, L"SWL focus popup"));
        return 0;
    }

    if (message == WM_KEYDOWN && key == VK_F9)
    {
        char title[32];

        if (GetForegroundWindow() == window && GetWindowTextA(window, title, sizeof(title)))
            puts(title);
        else
            puts("Key reached a window outside the foreground");
        return 0;
    }
    return DefWindowProcW(window, message, key, param);
}

int main(void)
{
    const WNDCLASSW cls = { .lpfnWndProc = focus_window_proc, .lpszClassName = L"SWLFocusProbe",
                             .hInstance = GetModuleHandleW(NULL) };
    HWND owner, popup, app, passive, plain;
    MSG message;
    int status;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (!RegisterClassW(&cls)) return 1;
    owner = CreateWindowW(cls.lpszClassName, L"SWL focus owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                          40, 50, 320, 220, NULL, NULL, cls.hInstance, NULL);
    popup = CreateWindowExW(WS_EX_TOOLWINDOW, cls.lpszClassName, L"SWL focus popup",
                            WS_POPUP | WS_THICKFRAME, 70, 100, 160, 90, owner, NULL, cls.hInstance, NULL);
    app = CreateWindowExW(WS_EX_APPWINDOW, cls.lpszClassName, L"SWL focus borderless",
                          WS_POPUP, 420, 50, 320, 220, NULL, NULL, cls.hInstance, NULL);
    passive = CreateWindowExW(WS_EX_APPWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, L"SWL focus passive",
                              WS_POPUP | WS_THICKFRAME, 420, 340, 320, 220, NULL, NULL, cls.hInstance, NULL);
    plain = CreateWindowW(cls.lpszClassName, L"SWL focus uncaptioned", WS_OVERLAPPEDWINDOW,
                          40, 340, 320, 220, NULL, NULL, cls.hInstance, NULL);
    if (!owner || !popup || !app || !passive || !plain)
    {
        fprintf(stderr, "Could not create an X11 focus test window\n");
        return 1;
    }

    /* a main window that draws its own title bar, like the one of SOLIDWORKS */
    SetWindowLongW(plain, GWL_STYLE, GetWindowLongW(plain, GWL_STYLE) & ~WS_CAPTION);
    ShowWindow(popup, SW_SHOWNOACTIVATE);
    ShowWindow(app, SW_SHOWNOACTIVATE);
    ShowWindow(passive, SW_SHOWNOACTIVATE);
    ShowWindow(plain, SW_SHOWNOACTIVATE);
    SetForegroundWindow(owner);
    while ((status = GetMessageW(&message, NULL, 0, 0)) > 0) DispatchMessageW(&message);
    return status < 0;
}
