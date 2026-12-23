/*
 * Checks that an embedded web page leaves the program's messages alone.
 *
 * SOLIDWORKS shows web pages inside its window, and reads the mouse in loops of its own while a button is down.
 * When Gecko, the browser engine of Wine, had something to do, it took messages out of the queue itself. The
 * loop then never saw the button go up: the click did nothing and the mouse stayed captured.
 *
 * The page here is always busy: it moves 300 boxes. The program posts messages to its window and reads them in a
 * loop; each must come out of that loop. Posted messages come before input and painting, so the test also checks
 * that the busy page does not hold up keys and painting.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o browsermsg.exe test_browser_messages.c -lole32 -luser32
 * Run:   wine browsermsg.exe
 * Exit code: 0 = passed, 1 = failed, 77 = skipped because there is no browser engine.
 */
#include <windows.h>
#include <stdio.h>

#define WM_TEST (WM_APP + 7)
#define COUNT 400

static BOOL from_loop;
static int in_loop, stolen, keys, paints;

static LRESULT CALLBACK host_proc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    if (msg == WM_TEST)
    {
        if (from_loop) in_loop++;
        else stolen++;
        return 0;
    }
    if (msg == WM_KEYDOWN && wparam == VK_F13)
    {
        if (from_loop) keys++;
        else stolen++;
    }
    if (msg == WM_PAINT)
    {
        paints++;
        ValidateRect( hwnd, NULL );
        return 0;
    }
    return DefWindowProcW( hwnd, msg, wparam, lparam );
}

/* run the program's message loop for a while */
static void pump( DWORD ms )
{
    DWORD end = GetTickCount() + ms;
    MSG msg;

    while ((int)(end - GetTickCount()) > 0)
    {
        if (!PeekMessageW( &msg, 0, 0, 0, PM_REMOVE ))
        {
            MsgWaitForMultipleObjects( 0, NULL, FALSE, 5, QS_ALLINPUT );
            continue;
        }
        from_loop = msg.message == WM_TEST || msg.message == WM_KEYDOWN;
        TranslateMessage( &msg );
        DispatchMessageW( &msg );
        from_loop = FALSE;
    }
}

int main( void )
{
    static const char page[] = "<html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\"><style>"
        "@keyframes m { from { left: 0px } to { left: 200px } }"
        "div { position: absolute; width: 40px; height: 40px; background: red; animation: m 1s linear infinite }"
        "</style></head><body><script>for (var i = 0; i < 300; i++)"
        "  document.write('<div style=\"top: ' + i % 150 + 'px\"></div>');</script><p id=\"p\">busy</p><script>var n = 0;"
        "setInterval(function() { document.getElementById('p').innerHTML = 'busy ' + ++n; }, 5);"
        "</script></body></html>";
    WNDCLASSW wc = { .lpfnWndProc = host_proc, .hInstance = GetModuleHandleW( NULL ), .lpszClassName = L"test host" };
    BOOL (WINAPI *init)(void) = (void *)GetProcAddress( LoadLibraryW( L"atl.dll" ), "AtlAxWinInit" );
    WCHAR path[MAX_PATH], file[MAX_PATH];
    DWORD start, slowest = 0, slowest_paint = 0;
    HWND hwnd, browser, other;
    HANDLE handle;
    int i, before;

    GetTempPathW( MAX_PATH, path );
    lstrcpynW( file, path, MAX_PATH - 40 );
    wsprintfW( file + lstrlenW( file ), L"browsermsg-%lu.html", GetCurrentProcessId() );
    handle = CreateFileW( file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, 0 );
    WriteFile( handle, page, sizeof(page) - 1, &start, NULL );
    CloseHandle( handle );

    OleInitialize( NULL );
    RegisterClassW( &wc );
    hwnd = CreateWindowW( L"test host", L"browser message test", WS_POPUP | WS_VISIBLE, 0, 0, 300, 200, 0, 0, 0, 0 );
    browser = init && init() ? CreateWindowW( L"AtlAxWin", file, WS_CHILD | WS_VISIBLE, 0, 0, 300, 200,
                                              hwnd, 0, 0, 0 ) : 0;
    /* the first start of a prefix installs the engine */
    for (i = 0; browser && i < 200 && !FindWindowW( L"nsAppShell:EventWindowClass", NULL ); i++) pump( 100 );
    pump( 3000 );
    DeleteFileW( file );
    if (!browser || !FindWindowW( L"nsAppShell:EventWindowClass", NULL ))
    {
        printf( "skipped: no browser engine\n" );
        return 77;
    }

    for (i = 0; i < COUNT; i++)
    {
        PostMessageW( hwnd, WM_TEST, i, 0 );
        if (i % 4 == 3) pump( 5 );
    }
    pump( 500 );
    printf( "messages: %d through the program's loop, %d taken by the browser\n", in_loop, stolen );

    SetForegroundWindow( hwnd );
    SetFocus( hwnd );
    pump( 300 );
    if (GetForegroundWindow() == hwnd)
    {
        for (i = 0; i < 20; i++)
        {
            before = keys + stolen;
            start = GetTickCount();
            keybd_event( VK_F13, 0, 0, 0 );
            while (keys + stolen == before && GetTickCount() - start < 3000) pump( 1 );
            slowest = max( slowest, GetTickCount() - start );
            keybd_event( VK_F13, 0, KEYEVENTF_KEYUP, 0 );
            pump( 20 );
        }
        printf( "keys: %d of 20 through the program's loop, slowest after %lu ms\n", keys, slowest );
    }
    else
    {
        printf( "keys: not tested, the window is not in front\n" );
        keys = 20;
    }

    other = CreateWindowW( L"test host", L"paint test", WS_POPUP | WS_VISIBLE, 320, 0, 100, 100, 0, 0, 0, 0 );
    pump( 200 );
    for (i = 0; i < 20; i++)
    {
        before = paints;
        start = GetTickCount();
        InvalidateRect( other, NULL, TRUE );
        while (paints == before && GetTickCount() - start < 3000) pump( 1 );
        slowest_paint = max( slowest_paint, GetTickCount() - start );
        pump( 13 );
    }
    printf( "painting: slowest after %lu ms\n", slowest_paint );

    i = in_loop == COUNT && !stolen && keys == 20 && slowest < 200 && slowest_paint < 200;
    printf( "%s\n", i ? "PASS" : "FAIL" );
    return !i;
}
