/* A second popup menu while this thread already shows one.
 *
 * Windows refuses TrackPopupMenu with ERROR_POPUP_ALREADY_ACTIVE then, unless the program passes
 * TPM_RECURSE. Wine opened the menu anyway. SOLIDWORKS makes such calls: with a menu open, it repeats the
 * last right-click when the mouse moves, and one CommandManager menu after the other appeared
 * (issue 85). Closing the second menu also made Wine forget the submenus of the first one, which then
 * stayed on the screen.
 *
 * The test needs no mouse and no keyboard; it opens a few menus for about two seconds. It passes on
 * Windows (build 26300). Exit 0 if everything is right.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o nestedmenu.exe nestedmenu.c -luser32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { OUTER, NORMAL_CALL, NORMAL_DONE, RECURSE_CALL, RECURSE_DONE, SUBMENU, CLOSING, ENDED, ENDED_CALL, ENDED_DONE };
static HMENU outer, inner;
static HWND owner;
static int stage, failures, inner_opened, other_opened;
static volatile LONG other_done;

static void check( int ok, const char *what )
{
    printf( "%s: %s\n", ok ? "ok  " : "FAIL", what );
    if (!ok) failures++;
}

static BOOL CALLBACK count_proc( HWND hwnd, LPARAM lp )
{
    char name[16] = "";
    if (GetClassNameA( hwnd, name, sizeof(name) ) && !strcmp( name, "#32768" ) && IsWindowVisible( hwnd )
        && GetWindowThreadProcessId( hwnd, NULL ) == GetCurrentThreadId()) ++*(int *)lp;
    return TRUE;
}

static int menus(void)
{
    int count = 0;
    EnumWindows( count_proc, (LPARAM)&count );
    return count;
}

static LRESULT CALLBACK other_proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    if (msg == WM_TIMER) { other_opened = menus(); EndMenu(); }
    return DefWindowProcA( hwnd, msg, wp, lp );
}

/* A menu of another thread has to work at the same time. Under Wine, its EndMenu closes the first menu
 * as well, so the test doesn't check that. */
static DWORD WINAPI other_thread( void *arg )
{
    HWND hwnd = CreateWindowA( "nestedmenu2", "other", WS_POPUP | WS_VISIBLE, 500, 100, 50, 50, 0, 0, 0, 0 );
    HMENU menu = CreatePopupMenu();
    AppendMenuA( menu, MF_STRING, 1, "other thread" );
    SetTimer( hwnd, 1, 150, NULL );
    TrackPopupMenu( menu, TPM_RETURNCMD, 520, 120, 0, hwnd, NULL );
    DestroyWindow( hwnd );
    DestroyMenu( menu );
    InterlockedExchange( &other_done, 1 );
    return 0;
}

static LRESULT CALLBACK owner_proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    GUITHREADINFO info = { sizeof(info) };
    DWORD error;

    if (msg != WM_TIMER) return DefWindowProcA( hwnd, msg, wp, lp );
    switch (stage)
    {
    case OUTER:
        check( menus() == 1, "the first menu is open" );
        stage = NORMAL_CALL;
        SetLastError( 0xdeadbeef );
        TrackPopupMenu( inner, TPM_RETURNCMD | TPM_RIGHTBUTTON, 260, 260, 0, hwnd, NULL );
        error = GetLastError();
        check( !inner_opened, "without TPM_RECURSE no second menu opens" );
        printf( "      last error %lu\n", error );
        check( error == ERROR_POPUP_ALREADY_ACTIVE, "the error is ERROR_POPUP_ALREADY_ACTIVE" );
        stage = NORMAL_DONE;
        break;
    case NORMAL_CALL:  /* a timer message from the second menu's own loop */
    case RECURSE_CALL:
    case ENDED_CALL:
        inner_opened = menus();
        EndMenu();
        break;
    case NORMAL_DONE:
        check( menus() == 1, "the first menu is still open afterwards" );
        stage = RECURSE_CALL;
        inner_opened = 0;
        TrackPopupMenu( inner, TPM_RECURSE | TPM_RETURNCMD, 260, 260, 0, hwnd, NULL );
        check( inner_opened == 2, "with TPM_RECURSE the second menu opens" );
        stage = RECURSE_DONE;
        break;
    case RECURSE_DONE:
        check( menus() == 1, "only the second menu closed" );
        GetGUIThreadInfo( GetCurrentThreadId(), &info );
        check( (info.flags & GUI_INMENUMODE) && info.hwndCapture, "the first menu has the mouse again" );
        PostMessageA( hwnd, WM_KEYDOWN, VK_DOWN, 0 );
        PostMessageA( hwnd, WM_KEYDOWN, VK_RIGHT, 0 );
        stage = SUBMENU;
        break;
    case SUBMENU:
        check( menus() == 2, "the first menu can open its submenu" );
        CloseHandle( CreateThread( NULL, 0, other_thread, NULL, 0, NULL ));
        stage = CLOSING;
        break;
    case CLOSING:
        if (other_done) EndMenu();
        break;
    case ENDED:  /* the first menu was told to close, but its TrackPopupMenu call hasn't returned yet */
        EndMenu();
        stage = ENDED_CALL;
        inner_opened = 0;
        SetLastError( 0xdeadbeef );
        TrackPopupMenu( inner, TPM_RETURNCMD, 260, 260, 0, hwnd, NULL );
        error = GetLastError();
        check( !inner_opened && error == ERROR_POPUP_ALREADY_ACTIVE, "right after EndMenu a second menu is still refused" );
        stage = ENDED_DONE;
        break;
    case ENDED_DONE:
        EndMenu();
        break;
    }
    return 0;
}

static DWORD WINAPI watchdog( void *arg )
{
    Sleep( 15000 );
    printf( "FAIL: still running after 15 seconds, stage %d\n", stage );
    ExitProcess( 2 );
}

int main(void)
{
    WNDCLASSA cls = { 0 };
    HMENU sub = CreatePopupMenu();
    MSG msg;
    int i;

    setvbuf( stdout, NULL, _IONBF, 0 );
    CloseHandle( CreateThread( NULL, 0, watchdog, NULL, 0, NULL ));
    cls.lpfnWndProc = owner_proc;
    cls.lpszClassName = "nestedmenu";
    RegisterClassA( &cls );
    cls.lpfnWndProc = other_proc;
    cls.lpszClassName = "nestedmenu2";
    RegisterClassA( &cls );
    owner = CreateWindowA( "nestedmenu", "nestedmenu", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 300, 200, 0, 0, 0, 0 );
    SetForegroundWindow( owner );

    AppendMenuA( sub, MF_STRING, 10, "in the submenu" );
    outer = CreatePopupMenu();
    AppendMenuA( outer, MF_POPUP, (UINT_PTR)sub, "submenu" );
    AppendMenuA( outer, MF_STRING, 2, "first menu" );
    inner = CreatePopupMenu();
    AppendMenuA( inner, MF_STRING, 3, "second menu" );

    SetTimer( owner, 1, 200, NULL );
    TrackPopupMenu( outer, TPM_RETURNCMD, 200, 200, 0, owner, NULL );
    KillTimer( owner, 1 );
    check( stage == CLOSING, "the first menu stayed open until the end" );
    for (i = 0; i < 20 || (!other_done && i < 200); i++) { while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageA( &msg ); Sleep( 10 ); }
    check( other_opened == 1, "another thread can open a menu at the same time" );
    check( !menus(), "no menu window is left over" );

    stage = ENDED;
    SetTimer( owner, 1, 200, NULL );
    TrackPopupMenu( outer, TPM_RETURNCMD, 200, 200, 0, owner, NULL );
    KillTimer( owner, 1 );
    printf( "%d failures\n", failures );
    return failures != 0;
}
