/*
 * winhooks.exe: window hooks of a thread, alone and together with others.
 *
 * Wine asked its server three times for each message to a thread with a window hook. The 3DEXPERIENCE
 * connector sets such a hook in SOLIDWORKS, which made moving the mouse and calls from other programs
 * slow (issue 154). A hook that is the only one of its kind is now called directly.
 *
 * The test checks the order of the calls when hooks are added and removed, also from inside a hook, nested
 * calls, threads, and different kinds at the same time. With an argument it also prints how long a message
 * takes. Exit 0 if all checks pass. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o winhooks.exe winhooks.c -luser32
 */
#include <stdio.h>
#include <windows.h>

static int failures, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf( "FAILED line %d: ", __LINE__ ); printf( __VA_ARGS__ ); printf( "\n" ); } } while (0)

static HHOOK first, second;
static HWND window;
static int first_calls, second_calls, depth, max_depth, remove_first, remove_second, add_second, nest;
static char order[64];

static LRESULT CALLBACK window_proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    if (msg == WM_USER) return wp + 1;
    return DefWindowProcA( hwnd, msg, wp, lp );
}

static LRESULT CALLBACK second_hook( int code, WPARAM wp, LPARAM lp )
{
    LRESULT ret;
    CWPSTRUCT *cwp = (CWPSTRUCT *)lp;

    if (cwp->message != WM_USER) return CallNextHookEx( second, code, wp, lp );
    second_calls++;
    strcat( order, "2" );
    if (remove_second) { CHECK( UnhookWindowsHookEx( second ), "remove second" ); remove_second = 0; }
    ret = CallNextHookEx( second, code, wp, lp );
    strcat( order, ")" );
    return ret;
}

static LRESULT CALLBACK first_hook( int code, WPARAM wp, LPARAM lp )
{
    LRESULT ret;
    CWPSTRUCT *cwp = (CWPSTRUCT *)lp;

    if (cwp->message != WM_USER) return CallNextHookEx( first, code, wp, lp );
    first_calls++;
    strcat( order, "1" );
    if (++depth > max_depth) max_depth = depth;
    CHECK( cwp->hwnd == window && code == HC_ACTION, "wrong window or code" );
    if (add_second) { add_second = 0; second = SetWindowsHookExA( WH_CALLWNDPROC, second_hook, 0, GetCurrentThreadId() ); }
    if (nest)
    {
        int n = --nest;
        CHECK( SendMessageA( window, WM_USER, 100 + n, 0 ) == 101 + n, "nested result" );
    }
    if (remove_first) { CHECK( UnhookWindowsHookEx( first ), "remove first" ); remove_first = 0; }
    ret = CallNextHookEx( first, code, wp, lp );
    CHECK( !ret, "next hook returned %d", (int)ret );
    depth--;
    strcat( order, ")" );
    return ret;
}

static LRESULT CALLBACK get_message_hook( int code, WPARAM wp, LPARAM lp )
{
    MSG *msg = (MSG *)lp;
    if (msg->message == WM_USER + 1) msg->wParam = 77;  /* a hook may change the message */
    return CallNextHookEx( 0, code, wp, lp );
}

static LRESULT CALLBACK cbt_hook( int code, WPARAM wp, LPARAM lp )
{
    return code == HCBT_CREATEWND ? 1 : CallNextHookEx( 0, code, wp, lp );  /* refuse new windows */
}

static LRESULT CALLBACK mouse_hook( int code, WPARAM wp, LPARAM lp ) { return CallNextHookEx( 0, code, wp, lp ); }

static void send_message( const char *expected, int line )
{
    LRESULT ret;
    order[0] = 0;
    ret = SendMessageA( window, WM_USER, 5, 0 );
    CHECK( ret == 6, "line %d: result %d", line, (int)ret );
    CHECK( !strcmp( order, expected ), "line %d: order %s, expected %s", line, order, expected );
}

static DWORD CALLBACK thread_proc( void *arg )
{
    int before = first_calls;
    HWND hwnd = CreateWindowA( "swl_winhooks", "other", 0, 0, 0, 10, 10, HWND_MESSAGE, 0, 0, 0 );
    SendMessageA( hwnd, WM_USER, 1, 0 );  /* the hook of the main thread must not see this */
    CHECK( first_calls == before, "hook called in another thread" );
    DestroyWindow( hwnd );
    return 0;
}

int main( int argc, char **argv )
{
    WNDCLASSA class = { 0, window_proc, 0, 0, 0, 0, 0, 0, 0, "swl_winhooks" };
    HHOOK other, low_level;
    HANDLE thread;
    LARGE_INTEGER freq, start, end;
    HWND hwnd;
    MSG msg;
    int i;

    RegisterClassA( &class );
    window = CreateWindowA( "swl_winhooks", "main", 0, 0, 0, 10, 10, HWND_MESSAGE, 0, 0, 0 );
    send_message( "", __LINE__ );

    first = SetWindowsHookExA( WH_CALLWNDPROC, first_hook, 0, GetCurrentThreadId() );
    send_message( "1)", __LINE__ );
    second = SetWindowsHookExA( WH_CALLWNDPROC, second_hook, 0, GetCurrentThreadId() );
    send_message( "21))", __LINE__ );          /* the newest hook comes first */
    CHECK( UnhookWindowsHookEx( second ), "remove second" );
    send_message( "1)", __LINE__ );
    CHECK( !UnhookWindowsHookEx( second ), "removed twice" );

    nest = 3; max_depth = 0;
    send_message( "1111))))", __LINE__ );
    CHECK( max_depth == 4, "depth %d", max_depth );

    add_second = 1;                    /* add another one while the first is being called */
    send_message( "1)", __LINE__ );
    send_message( "21))", __LINE__ );
    remove_second = 1;                 /* remove the current one, the next must still be called */
    send_message( "21))", __LINE__ );
    send_message( "1)", __LINE__ );
    remove_first = 1;                  /* remove the only one while it is being called */
    send_message( "1)", __LINE__ );
    send_message( "", __LINE__ );

    first = SetWindowsHookExA( WH_CALLWNDPROC, first_hook, GetModuleHandleA( 0 ), GetCurrentThreadId() );
    send_message( "1)", __LINE__ );            /* the same with a module */
    thread = CreateThread( 0, 0, thread_proc, 0, 0, 0 );
    while (MsgWaitForMultipleObjects( 1, &thread, FALSE, 5000, QS_ALLINPUT ) == 1)
        while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageA( &msg );
    UnhookWindowsHookEx( first );

    /* different kinds at the same time, and a global hook of yet another kind */
    first = SetWindowsHookExA( WH_CALLWNDPROC, first_hook, 0, GetCurrentThreadId() );
    other = SetWindowsHookExA( WH_GETMESSAGE, get_message_hook, 0, GetCurrentThreadId() );
    low_level = SetWindowsHookExA( WH_MOUSE_LL, mouse_hook, GetModuleHandleA( 0 ), 0 );
    PostMessageA( window, WM_USER + 1, 1, 0 );
    CHECK( GetMessageA( &msg, window, WM_USER + 1, WM_USER + 1 ) && msg.wParam == 77, "WH_GETMESSAGE: %d", (int)msg.wParam );
    send_message( "1)", __LINE__ );
    UnhookWindowsHookEx( low_level );
    UnhookWindowsHookEx( other );
    PostMessageA( window, WM_USER + 1, 1, 0 );
    CHECK( GetMessageA( &msg, window, WM_USER + 1, WM_USER + 1 ) && msg.wParam == 1, "after removing: %d", (int)msg.wParam );

    if (argc > 1)                      /* how long does a message take with one hook? */
    {
        QueryPerformanceFrequency( &freq );
        QueryPerformanceCounter( &start );
        for (i = 0; i < 20000; i++) { order[0] = 0; SendMessageA( window, WM_USER, i, 0 ); }
        QueryPerformanceCounter( &end );
        printf( "%.1f us per message with one hook\n", (end.QuadPart - start.QuadPart) * 1e6 / freq.QuadPart / i );
    }
    UnhookWindowsHookEx( first );

    other = SetWindowsHookExA( WH_CBT, cbt_hook, 0, GetCurrentThreadId() );
    hwnd = CreateWindowA( "swl_winhooks", "refused", 0, 0, 0, 10, 10, HWND_MESSAGE, 0, 0, 0 );
    CHECK( !hwnd, "WH_CBT didn't refuse the window" );
    UnhookWindowsHookEx( other );
    hwnd = CreateWindowA( "swl_winhooks", "allowed", 0, 0, 0, 10, 10, HWND_MESSAGE, 0, 0, 0 );
    CHECK( hwnd != 0, "no window after removing WH_CBT" );

    printf( "%d checks, %d failed\n", checks, failures );
    return failures != 0;
}
