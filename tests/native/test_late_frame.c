/*
 * Opens a window that becomes resizable after it was created, for tests/run-x11-ui-smoke.sh.
 *
 * SOLIDWORKS adds WS_THICKFRAME to its Measure and Add-Ins windows without SWP_FRAMECHANGED. Windows still draws
 * their title bars like all others. Wine found that the content did not fit the new frame, and turned off the
 * title bar of the window manager for them.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o late-frame.exe test_late_frame.c -luser32
 * Run:   wine late-frame.exe SECONDS, then look at the _MOTIF_WM_HINTS of the window "SWL late frame"
 */
#include <windows.h>
#include <stdlib.h>

int main( int argc, char **argv )
{
    WNDCLASSW wc = { .lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW( NULL ),
                     .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1), .lpszClassName = L"SWL late frame" };
    DWORD end = GetTickCount() + 1000 * (argc > 1 ? atoi( argv[1] ) : 5);
    HWND hwnd;
    MSG msg;

    RegisterClassW( &wc );
    hwnd = CreateWindowW( L"SWL late frame", L"SWL late frame", WS_POPUP | WS_CAPTION | WS_SYSMENU,
                          300, 300, 400, 200, 0, 0, 0, 0 );
    SetWindowLongW( hwnd, GWL_STYLE, GetWindowLongW( hwnd, GWL_STYLE ) | WS_THICKFRAME );
    SetWindowPos( hwnd, 0, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_SHOWWINDOW );
    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageW( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageW( &msg );
        MsgWaitForMultipleObjects( 0, NULL, FALSE, 50, QS_ALLINPUT );
    }
    return 0;
}
