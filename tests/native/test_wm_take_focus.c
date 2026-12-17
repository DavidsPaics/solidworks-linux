/* Test windows for the Openbox WM_TAKE_FOCUS regression. */
#include <windows.h>
#include <stdio.h>

int main(void)
{
    HWND owner, popup, app, passive;
    MSG message;
    int status;

    owner = CreateWindowW(L"STATIC", L"SWL focus owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                          40, 50, 320, 220, NULL, NULL, NULL, NULL);
    popup = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"SWL focus popup",
                            WS_POPUP | WS_THICKFRAME, 70, 100, 160, 90, owner, NULL, NULL, NULL);
    app = CreateWindowExW(WS_EX_APPWINDOW, L"STATIC", L"SWL focus borderless",
                          WS_POPUP | WS_THICKFRAME, 420, 50, 320, 220, NULL, NULL, NULL, NULL);
    passive = CreateWindowExW(WS_EX_APPWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"SWL focus passive",
                              WS_POPUP | WS_THICKFRAME, 420, 340, 320, 220, NULL, NULL, NULL, NULL);
    if (!owner || !popup || !app || !passive)
    {
        fprintf(stderr, "Could not create an X11 focus test window\n");
        return 1;
    }

    ShowWindow(popup, SW_SHOWNOACTIVATE);
    ShowWindow(app, SW_SHOWNOACTIVATE);
    ShowWindow(passive, SW_SHOWNOACTIVATE);
    SetForegroundWindow(owner);
    while ((status = GetMessageW(&message, NULL, 0, 0)) > 0) DispatchMessageW(&message);
    return status < 0;
}
