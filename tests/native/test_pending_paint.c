/* A window that has to be painted as a whole stays that way when it is moved or resized without a repaint, and a window
 * that has to be painted in part keeps just that part. Checked on Windows 11.
 *
 * SOLIDWORKS resizes dialogs such as File > Properties like this: it marks the place of a control in the dialog, and moves
 * the control without a repaint. The rest of the buttons and frames stayed unpainted.
 *
 * Exit status 0 if everything is right. Shows a small window for about three seconds, without activating it.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o test_pending_paint.exe test_pending_paint.c -lgdi32 */
#include <windows.h>
#include <stdio.h>

static HWND parent;
static int failures;

static LRESULT CALLBACK proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    if (msg == WM_PAINT)
    {
        PAINTSTRUCT ps;
        BeginPaint( hwnd, &ps );
        EndPaint( hwnd, &ps );
        return 0;
    }
    return DefWindowProcA( hwnd, msg, wp, lp );
}

static void flush( void )
{
    DWORD end = GetTickCount() + 20;
    MSG msg;

    do
    {
        while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageA( &msg );
        Sleep( 5 );
    } while ((int)(end - GetTickCount()) > 0);
    RedrawWindow( parent, NULL, 0, RDW_VALIDATE | RDW_ALLCHILDREN );
}

static void check( const char *what, HWND hwnd, const RECT *expected )
{
    HRGN rgn = CreateRectRgn( 0, 0, 0, 0 );
    int type = GetUpdateRgn( hwnd, rgn, FALSE );
    RECT r = { 0 };
    BOOL ok;

    GetRgnBox( rgn, &r );
    ok = type != COMPLEXREGION && EqualRect( &r, expected );
    printf( "%s %s: (%ld,%ld)-(%ld,%ld)\n", ok ? "ok  " : "FAIL", what, r.left, r.top, r.right, r.bottom );
    if (!ok) failures++;
    DeleteObject( rgn );
}

int main( void )
{
    static const struct { const char *name; UINT style; DWORD ex; } kinds[] =
    {
        { "child", 0, 0 },
        { "child with CS_HREDRAW | CS_VREDRAW", CS_HREDRAW | CS_VREDRAW, 0 },
        { "child with WS_EX_TRANSPARENT", 0, WS_EX_TRANSPARENT },
    };
    static const struct { const char *name; int x, y, cx, cy; } moves[] =
    {
        { "same place", 20, 20, 100, 60 },
        { "moved", 40, 50, 100, 60 },
        { "larger", 20, 20, 150, 90 },
        { "wider", 20, 20, 150, 60 },
        { "smaller", 20, 20, 80, 50 },
        { "moved and larger", 40, 50, 150, 90 },
    };
    static const char *names[] = { "nothing invalid", "part invalid", "all invalid" };
    static const RECT part = { 10, 10, 30, 20 }, upper_half = { 0, 0, 100, 30 }, all = { 0, 0, 100, 60 };
    static const UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
    WNDCLASSA cls = { .lpfnWndProc = proc, .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1) };
    unsigned int i, j, k;
    char text[200];
    HWND child;
    RECT r;

    cls.lpszClassName = "pending paint parent";
    RegisterClassA( &cls );
    parent = CreateWindowExA( WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, "pending paint parent", "", WS_POPUP | WS_BORDER,
                              60, 60, 300, 220, 0, 0, 0, NULL );
    ShowWindow( parent, SW_SHOWNOACTIVATE );
    for (i = 0; i < ARRAYSIZE(kinds); i++)
    {
        char name[40];

        sprintf( name, "pending paint child %u", i );
        cls.lpszClassName = name;
        cls.style = kinds[i].style;
        RegisterClassA( &cls );
        child = CreateWindowExA( kinds[i].ex, name, "", WS_CHILD | WS_VISIBLE, 20, 20, 100, 60, parent, 0, 0, NULL );
        for (j = 0; j < 3; j++) for (k = 0; k < ARRAYSIZE(moves); k++)
        {
            SetWindowPos( child, 0, 20, 20, 100, 60, flags );
            flush();
            if (j) InvalidateRect( child, j == 1 ? &part : NULL, TRUE );
            SetWindowPos( child, 0, moves[k].x, moves[k].y, moves[k].cx, moves[k].cy, flags | SWP_NOREDRAW );
            SetRect( &r, 0, 0, moves[k].cx, moves[k].cy );
            if (!j) SetRectEmpty( &r );
            sprintf( text, "%s, %s, %s", kinds[i].name, names[j], moves[k].name );
            check( text, child, j == 1 ? &part : &r );
        }

        /* only the upper half of the child is in the invalid part of the parent */
        SetWindowPos( child, 0, 20, 20, 100, 60, flags );
        flush();
        SetRect( &r, 0, 0, 300, 50 );
        InvalidateRect( parent, &r, TRUE );
        SetWindowPos( child, 0, 40, 50, 100, 60, flags | SWP_NOREDRAW );
        sprintf( text, "%s, upper half invalid, moved", kinds[i].name );
        check( text, child, &upper_half );

        /* only the upper half of the child is inside the parent */
        GetClientRect( parent, &r );
        SetWindowPos( child, 0, 20, r.bottom - 30, 100, 60, flags );
        flush();
        InvalidateRect( parent, NULL, TRUE );
        sprintf( text, "%s, lower half outside the parent", kinds[i].name );
        check( text, child, &upper_half );
        SetWindowPos( child, 0, 40, 50, 100, 60, flags | SWP_NOREDRAW );
        sprintf( text, "%s, lower half outside the parent, moved inside", kinds[i].name );
        check( text, child, &all );
        DestroyWindow( child );
    }
    DestroyWindow( parent );
    printf( "%d failures\n", failures );
    return !!failures;
}
