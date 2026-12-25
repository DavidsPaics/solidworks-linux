/* A maximized window that draws its title bar itself (no WS_CAPTION), like the main window of SOLIDWORKS, covers the
 * whole screen if there is no panel. A topmost window without an owner must still be in front of it. The list of
 * variables that SOLIDWORKS opens after "=" is such a window.
 *
 * Needs a window manager. The test compares what is on the screen. Exit status 0 if everything is right.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o test_maximized_topmost.exe test_maximized_topmost.c -luser32 -lgdi32 */
#include <windows.h>
#include <stdio.h>

static const DWORD frame = WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
static int failures;

static void pump( DWORD time )
{
    DWORD end = GetTickCount() + time;
    MSG msg;

    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageA( &msg );
        Sleep( 5 );
    }
}

static LRESULT CALLBACK main_proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    if (msg == WM_NCCALCSIZE && wp) return 0;  /* no frame */
    return DefWindowProcA( hwnd, msg, wp, lp );
}

static void check_color( const char *what, int x, int y, COLORREF expected )
{
    HDC dc = GetDC( 0 );
    COLORREF color = GetPixel( dc, x, y );

    ReleaseDC( 0, dc );
    printf( "%s %s: color at (%d,%d) is %06lx, expected %06lx\n", color == expected ? "ok  " : "FAIL", what, x, y, color, expected );
    if (color != expected) failures++;
}

/* shown as an active window, and then the main window gets the focus back, as in SOLIDWORKS */
static HWND open_popup( HWND main_window )
{
    HWND popup = CreateWindowExA( WS_EX_TOPMOST | WS_EX_TOOLWINDOW, "topmost popup", "list", WS_POPUP | WS_BORDER,
                                  300, 300, 250, 60, 0, 0, 0, 0 );
    ShowWindow( popup, SW_SHOW );
    SetForegroundWindow( main_window );
    pump( 700 );
    return popup;
}

int main( void )
{
    WNDCLASSA main_class = { .lpfnWndProc = main_proc, .lpszClassName = "own title bar" };
    WNDCLASSA popup_class = { .lpfnWndProc = DefWindowProcA, .lpszClassName = "topmost popup" };
    int cx = GetSystemMetrics( SM_CXSCREEN ), cy = GetSystemMetrics( SM_CYSCREEN );
    HWND hwnd, popup;
    RECT rect;

    main_class.hbrBackground = CreateSolidBrush( RGB(0,0,255) );
    popup_class.hbrBackground = CreateSolidBrush( RGB(255,0,0) );
    RegisterClassA( &main_class );
    RegisterClassA( &popup_class );

    hwnd = CreateWindowA( "own title bar", "maximized", frame, 50, 50, 600, 400, 0, 0, 0, 0 );
    SetWindowLongA( hwnd, GWL_STYLE, frame );  /* CreateWindow adds WS_CAPTION */
    SetWindowPos( hwnd, 0, 50, 50, 600, 400, SWP_NOZORDER | SWP_FRAMECHANGED );
    SetForegroundWindow( hwnd );
    pump( 500 );
    SetWindowLongA( hwnd, GWL_STYLE, frame | WS_MAXIMIZE );
    SetWindowPos( hwnd, 0, 0, 0, cx, cy, SWP_NOZORDER | SWP_FRAMECHANGED );
    pump( 700 );
    GetWindowRect( hwnd, &rect );
    printf( "main window (%ld,%ld)-(%ld,%ld), screen %dx%d, active %d\n", rect.left, rect.top, rect.right, rect.bottom, cx, cy, GetForegroundWindow() == hwnd );

    check_color( "maximized window", 400, 330, RGB(0,0,255) );
    popup = open_popup( hwnd );
    check_color( "topmost window over the maximized window", 400, 330, RGB(255,0,0) );
    DestroyWindow( popup );
    pump( 300 );
    check_color( "topmost window closed", 400, 330, RGB(0,0,255) );

    /* still right after the window was made smaller and maximized again */
    SetWindowLongA( hwnd, GWL_STYLE, frame );
    SetWindowPos( hwnd, 0, 50, 50, 600, 400, SWP_NOZORDER | SWP_FRAMECHANGED );
    pump( 700 );
    GetWindowRect( hwnd, &rect );
    printf( "%s restored: (%ld,%ld)-(%ld,%ld)\n", rect.right - rect.left == 600 && rect.bottom - rect.top == 400 ? "ok  " : "FAIL",
            rect.left, rect.top, rect.right, rect.bottom );
    if (rect.right - rect.left != 600 || rect.bottom - rect.top != 400) failures++;
    SetWindowLongA( hwnd, GWL_STYLE, frame | WS_MAXIMIZE );
    SetWindowPos( hwnd, 0, 0, 0, cx, cy, SWP_NOZORDER | SWP_FRAMECHANGED );
    pump( 700 );
    GetWindowRect( hwnd, &rect );
    printf( "%s maximized again: (%ld,%ld)-(%ld,%ld)\n", !rect.left && !rect.top && rect.right == cx && rect.bottom == cy ? "ok  " : "FAIL",
            rect.left, rect.top, rect.right, rect.bottom );
    if (rect.left || rect.top || rect.right != cx || rect.bottom != cy) failures++;
    popup = open_popup( hwnd );
    check_color( "topmost window after maximizing again", 400, 330, RGB(255,0,0) );
    DestroyWindow( popup );
    DestroyWindow( hwnd );
    printf( "%d failures\n", failures );
    return failures != 0;
}
