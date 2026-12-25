/* A program must survive the end of Wine's desktop process (explorer.exe). The window that confines the pointer belongs
 * to that process. Requests for it fail afterwards, and the X library's default error handler ends the program.
 *
 * Ends the desktop process, so nothing else should run in the prefix. With the argument "wait" the program stays open for
 * five seconds at the end, to check from outside that the pointer isn't grabbed.
 *
 * Exit status 0 if everything is right.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o test_desktop_gone.exe test_desktop_gone.c -lgdi32 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static void pump( DWORD ms )
{
    DWORD end = GetTickCount() + ms;
    MSG msg;

    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageA( &msg );
        Sleep( 10 );
    }
}

static LRESULT CALLBACK proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    if (msg == WM_TIMER)
    {
        KillTimer( hwnd, wp );
        if (wp == 1) PostMessageA( hwnd, WM_KEYDOWN, VK_ESCAPE, 0x10001 );  /* ends moving */
        if (wp == 2) EndMenu();
        return 0;
    }
    return DefWindowProcA( hwnd, msg, wp, lp );
}

static void use_pointer( HWND hwnd, const char *when )
{
    HMENU menu = CreatePopupMenu();
    RECT rect = { 50, 50, 150, 150 };

    AppendMenuA( menu, MF_STRING, 1, "entry" );
    SetTimer( hwnd, 1, 300, NULL );
    SendMessageA( hwnd, WM_SYSCOMMAND, SC_MOVE | HTCAPTION, MAKELPARAM( 200, 110 ) );
    pump( 100 );
    printf( "ok   %s: moved a window\n", when );
    SetTimer( hwnd, 2, 300, NULL );
    TrackPopupMenu( menu, 0, 200, 200, 0, hwnd, NULL );
    pump( 100 );
    printf( "ok   %s: opened a menu\n", when );
    ClipCursor( &rect );
    pump( 200 );
    ClipCursor( NULL );
    pump( 200 );
    printf( "ok   %s: confined the pointer and released it\n", when );
    DestroyMenu( menu );
}

static int child( BOOL wait )
{
    WNDCLASSA cls = { .lpfnWndProc = proc, .lpszClassName = "desktop gone", .hbrBackground = GetStockObject( WHITE_BRUSH ) };
    RECT rect = { 50, 50, 150, 150 };
    HANDLE process;
    HWND hwnd;
    DWORD pid;

    setvbuf( stdout, NULL, _IONBF, 0 );
    RegisterClassA( &cls );
    hwnd = CreateWindowA( cls.lpszClassName, "desktop gone", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 400, 300, 0, 0, 0, NULL );
    SetForegroundWindow( hwnd );
    pump( 500 );
    use_pointer( hwnd, "before" );

    ClipCursor( &rect );  /* the pointer is confined when the process ends */
    pump( 200 );
    GetWindowThreadProcessId( GetDesktopWindow(), &pid );
    process = OpenProcess( PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid );
    if (!process || !TerminateProcess( process, 0 ) || WaitForSingleObject( process, 5000 ))
    {
        printf( "FAIL the desktop process %lx can't be ended\n", pid );
        return 1;
    }
    pump( 500 );
    use_pointer( hwnd, "after" );
    if (wait) pump( 5000 );
    DestroyWindow( hwnd );
    return 42;
}

int main( int argc, char **argv )
{
    PROCESS_INFORMATION info;
    STARTUPINFOA startup = { sizeof(startup) };
    BOOL wait = argc > 1 && !strcmp( argv[argc - 1], "wait" );
    char cmd[MAX_PATH + 20];
    DWORD code = 0;

    if (argc > 1 && !strcmp( argv[1], "child" )) return child( wait );

    GetModuleFileNameA( NULL, cmd + 1, MAX_PATH );
    cmd[0] = '"';
    strcat( cmd, wait ? "\" child wait" : "\" child" );
    if (!CreateProcessA( NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &info )) return 1;
    WaitForSingleObject( info.hProcess, 20000 );
    GetExitCodeProcess( info.hProcess, &code );
    printf( "%s the program ended with %lu, expected 42\n", code == 42 ? "ok  " : "FAIL", code );
    return code != 42;
}
