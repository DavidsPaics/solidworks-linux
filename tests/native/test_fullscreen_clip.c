/* Shows a window that covers the whole screen, for a check whether Wine grabs the pointer for it.
 * "maximized" is a maximized window with a maximize button that draws its title bar itself (no WS_CAPTION), like
 * the main window of SOLIDWORKS. Wine must leave the pointer to the window manager and to other programs.
 * "fullscreen" is a window like that of a game. Wine keeps the pointer inside it.
 *
 * Wine decides when the window becomes active again, so a small window is opened and closed first.
 * Prints "ready" and stays for 3 seconds. x11_pointer_grabbed.c checks the pointer; see run-gui-smoke.sh.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o test_fullscreen_clip.exe test_fullscreen_clip.c -luser32 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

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

int main( int argc, char **argv )
{
    WNDCLASSA class = { .lpfnWndProc = DefWindowProcA, .lpszClassName = "clip test", .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1) };
    DWORD style = WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    HWND hwnd, dialog;
    RECT rect;

    if (argc < 2) return 1;
    if (!strcmp( argv[1], "maximized" )) style |= WS_MAXIMIZE | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    else style |= WS_POPUP;

    RegisterClassA( &class );
    hwnd = CreateWindowA( "clip test", "clip test", style, 0, 0, GetSystemMetrics( SM_CXSCREEN ), GetSystemMetrics( SM_CYSCREEN ), 0, 0, 0, 0 );
    SetWindowLongA( hwnd, GWL_STYLE, style );  /* CreateWindow adds WS_CAPTION */
    SetWindowPos( hwnd, 0, 0, 0, GetSystemMetrics( SM_CXSCREEN ), GetSystemMetrics( SM_CYSCREEN ), SWP_NOZORDER | SWP_FRAMECHANGED );
    SetForegroundWindow( hwnd );
    pump( 1200 );  /* Wine waits for a second after it released the pointer */
    dialog = CreateWindowA( "clip test", "dialog", WS_POPUPWINDOW | WS_CAPTION | WS_VISIBLE, 100, 100, 200, 100, hwnd, 0, 0, 0 );
    pump( 300 );
    DestroyWindow( dialog );
    SetForegroundWindow( hwnd );
    pump( 500 );
    GetWindowRect( hwnd, &rect );
    printf( "ready: style %08lx, window (%ld,%ld)-(%ld,%ld)\n", GetWindowLongA( hwnd, GWL_STYLE ), rect.left, rect.top, rect.right, rect.bottom );
    fflush( stdout );
    pump( 3000 );
    DestroyWindow( hwnd );
    return 0;
}
