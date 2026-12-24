/*
 * showbehind.exe: a window that is shown behind another one stays there.
 *
 * With a compositing manager, an X11 window gets Expose events even when it is covered. Wine took them as a sign
 * that the window is in front, and moved it to the front of its own order. The next click then went to the window
 * behind. In SOLIDWORKS, a click after Ctrl+Tab brought the previous document back (issue 174).
 *
 * Needs a compositing manager, for example x11_compositor.c. Exit 0 if the window stays behind. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o showbehind.exe showbehind.c -luser32
 */
#include <stdio.h>
#include <windows.h>

static HWND front;

static void handle_messages( DWORD ms )
{
    DWORD start = GetTickCount();
    MSG msg;

    while (GetTickCount() - start < ms)
    {
        while (PeekMessageW( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageW( &msg );
        Sleep( 5 );
    }
}

static BOOL is_above_front( HWND hwnd )
{
    HWND next;

    for (next = GetTopWindow( 0 ); next && next != front; next = GetWindow( next, GW_HWNDNEXT ))
        if (next == hwnd) return TRUE;
    return FALSE;
}

int main( void )
{
    WNDCLASSW class = {0};
    int i, failures = 0;
    HWND behind;
    RECT rect;

    class.lpfnWndProc = DefWindowProcW;
    class.lpszClassName = L"showbehind";
    class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW( &class );
    /* not under the mouse, which is in the middle of a new X server: without a window manager the window behind is in
     * front on the screen, and then Wine is right to bring the window under the mouse to the front */
    front = CreateWindowExW( 0, class.lpszClassName, L"front", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             50, 50, 400, 250, 0, 0, 0, NULL );
    SetForegroundWindow( front );
    handle_messages( 500 );
    GetWindowRect( front, &rect );

    for (i = 0; i < 4; i++)
    {
        behind = CreateWindowExW( WS_EX_APPWINDOW, class.lpszClassName, L"behind", WS_POPUP, rect.left, rect.top,
                                  rect.right - rect.left, rect.bottom - rect.top, 0, 0, 0, NULL );
        SetWindowPos( behind, front, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW );
        if (is_above_front( behind ))
        {
            printf( "NOT OK the window is in front right away\n" );
            failures++;
        }
        handle_messages( 400 );
        if (is_above_front( behind ))
        {
            printf( "NOT OK the window came to the front by itself\n" );
            failures++;
        }
        DestroyWindow( behind );
        handle_messages( 50 );
    }
    printf( failures ? "FAILED\n" : "ok: a window that is shown behind another one stays there\n" );
    return failures != 0;
}
