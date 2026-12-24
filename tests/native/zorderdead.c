/*
 * zorderdead.exe: placing a window behind one that is just being destroyed or created must not harm Wine.
 *
 * Such a window is no longer (or not yet) among its siblings. Wine's server put the other window into the
 * wrong list then, took the head of that list for a window, and crashed. It isn't only for programs that ask
 * for it: Wine places a window with an owner behind the window right above the owner, which can belong to
 * another program that is just closing. SOLIDWORKS ended during its start that way (issue 161).
 *
 * The test prints what SetWindowPos does in these cases, and checks that the order of the other windows is
 * intact afterwards. Exit 0 if it is. It passes on Windows too. Windows ignores the whole call in WM_NCDESTROY;
 * Wine still moves the window. In WM_NCCREATE, Windows removes the moved window from the list of its siblings;
 * Wine doesn't. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o zorderdead.exe zorderdead.c -luser32
 */
#include <stdio.h>
#include <windows.h>

static HWND parent, first, last;
static int failures;
static const char *when;

static void check( const char *what, BOOL ok )
{
    printf( "%s %s\n", ok ? "ok    " : "NOT OK", what );
    if (!ok) failures++;
}

static BOOL is_listed( HWND hwnd )
{
    HWND child;
    int count = 0;

    for (child = GetWindow( parent, GW_CHILD ); child && count < 20; child = GetWindow( child, GW_HWNDNEXT ), count++)
        if (child == hwnd) return TRUE;
    return FALSE;
}

static void place_behind( HWND hwnd )
{
    RECT rect;
    BOOL ret;

    SetLastError( 0 );
    ret = SetWindowPos( first, hwnd, 30, 40, 50, 60, SWP_NOACTIVATE );
    printf( "       %s: returns %d, error %lu, listed %d", when, ret, GetLastError(), is_listed( hwnd ));
    GetWindowRect( first, &rect );
    MapWindowPoints( NULL, parent, (POINT *)&rect, 2 );
    printf( ", moved %d, next %s\n", rect.left == 30, GetWindow( first, GW_HWNDNEXT ) == last ? "last" :
            GetWindow( first, GW_HWNDNEXT ) == hwnd ? "this" : GetWindow( first, GW_HWNDNEXT ) ? "other" : "none" );
    SetWindowPos( first, HWND_TOP, 0, 0, 10, 10, SWP_NOACTIVATE );
}

static LRESULT CALLBACK wndproc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    switch (msg)
    {
    case WM_NCCREATE:  when = "WM_NCCREATE "; place_behind( hwnd ); break;
    case WM_CREATE:    when = "WM_CREATE   "; place_behind( hwnd ); break;
    case WM_DESTROY:   when = "WM_DESTROY  "; place_behind( hwnd ); break;
    case WM_NCDESTROY: when = "WM_NCDESTROY"; place_behind( hwnd ); break;
    }
    return DefWindowProcW( hwnd, msg, wp, lp );
}

int main( void )
{
    WNDCLASSW cls = { 0 };
    HWND hwnd;
    int i;

    setvbuf( stdout, NULL, _IONBF, 0 );
    cls.lpfnWndProc = wndproc;
    cls.lpszClassName = L"zorderdead";
    RegisterClassW( &cls );
    parent = CreateWindowW( L"static", L"parent", WS_OVERLAPPEDWINDOW, 0, 0, 300, 300, 0, 0, 0, 0 );
    last   = CreateWindowW( L"static", L"last", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, parent, 0, 0, 0 );
    first  = CreateWindowW( L"static", L"first", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, parent, 0, 0, 0 );
    SetWindowPos( first, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE );

    for (i = 0; i < 3; i++)
    {
        hwnd = CreateWindowW( L"zorderdead", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, parent, 0, 0, 0 );
        check( "the window exists", IsWindow( hwnd ));
        DestroyWindow( hwnd );
        check( "the window is gone", !IsWindow( hwnd ));
        check( "the others are still listed", is_listed( first ) && is_listed( last ));
        check( "in the same order", GetWindow( parent, GW_CHILD ) == first && GetWindow( first, GW_HWNDNEXT ) == last &&
               GetWindow( last, GW_HWNDPREV ) == first && !GetWindow( last, GW_HWNDNEXT ));
    }
    DestroyWindow( parent );
    printf( "%d failures\n", failures );
    return failures != 0;
}
