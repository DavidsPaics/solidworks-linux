/* Resizing a window with WS_EX_TRANSPARENT: it has to be painted again as a whole.
 *
 * SOLIDWORKS edits a table cell in a transparent window. When the cell is opened, it shrinks that window from the size of the
 * view to the size of the cell, enlarges it again without a repaint and calls UpdateWindow. It lays out the text in the WM_PAINT
 * it expects from that. Without the WM_PAINT the cell stayed blank. The second part repeats these steps.
 *
 * A window that is only moved takes its picture along, transparent or not. Checked on Windows 11.
 *
 * Exit status 0 if everything is right. Shows a small window for two seconds, without activating it.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o test_transparent_resize.exe test_transparent_resize.c -lgdi32 */
#include <windows.h>
#include <stdio.h>

static int failures, paints;

static void check( BOOL ok, const char *what, const RECT *r )
{
    printf( "%s %s: (%ld,%ld)-(%ld,%ld)\n", ok ? "ok  " : "FAIL", what, r->left, r->top, r->right, r->bottom );
    if (!ok) failures++;
}

static LRESULT CALLBACK proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    if (msg == WM_PAINT)
    {
        PAINTSTRUCT ps;
        BeginPaint( hwnd, &ps );
        EndPaint( hwnd, &ps );
        paints++;
        return 0;
    }
    return DefWindowProcA( hwnd, msg, wp, lp );
}

static void flush( HWND parent )
{
    DWORD end = GetTickCount() + 150;
    MSG msg;

    while (GetTickCount() < end)
    {
        while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageA( &msg );
        Sleep( 10 );
    }
    RedrawWindow( parent, NULL, 0, RDW_VALIDATE | RDW_ALLCHILDREN );
}

/* expect: 1 = the whole client area must be invalid, 0 = nothing, -1 = only show it */
static void test( HWND parent, HWND child, int x, int y, int cx, int cy, UINT flags, int expect, const char *what )
{
    RECT r = {0}, client, p = {0};
    char text[200];
    BOOL ok;

    SetWindowPos( child, 0, 10, 10, 200, 150, SWP_NOZORDER | SWP_NOACTIVATE );
    flush( parent );
    SetWindowPos( child, 0, x, y, cx, cy, flags | SWP_NOZORDER | SWP_NOACTIVATE );
    GetUpdateRect( child, &r, FALSE );
    GetUpdateRect( parent, &p, FALSE );
    GetClientRect( child, &client );
    ok = expect == -1 || (expect ? EqualRect( &r, &client ) : IsRectEmpty( &r ));
    paints = 0;
    UpdateWindow( child );
    snprintf( text, sizeof(text), "%s, %d paints, parent (%ld,%ld)-(%ld,%ld)", what, paints, p.left, p.top, p.right, p.bottom );
    check( ok && (expect == -1 || paints == expect), text, &r );
}

static void show( const char *step, HWND view, HWND dlg, HWND edit )
{
    HWND h[3] = { view, dlg, edit };
    RECT r;
    int i;

    printf( "     %-34s invalid:", step );
    for (i = 0; i < 3; i++)
    {
        SetRectEmpty( &r );
        GetUpdateRect( h[i], &r, FALSE );
        printf( " %s (%ld,%ld)-(%ld,%ld)", i == 0 ? "view" : i == 1 ? "dialog" : "editor", r.left, r.top, r.right, r.bottom );
    }
    printf( "\n" );
}

/* the steps SOLIDWORKS does when a table cell is opened */
static void sequence( HWND parent )
{
    HINSTANCE inst = GetModuleHandleA( NULL );
    HWND view, dlg, edit;
    RECT cell = { 80, 60, 180, 90 };

    printf( "opening a table cell\n" );
    view = CreateWindowExA( 0, "swl transparent resize", "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                            0, 0, 280, 200, parent, 0, inst, NULL );
    dlg = CreateWindowExA( WS_EX_TRANSPARENT, "swl transparent resize", "", WS_CHILD | WS_VISIBLE, 0, 0, 280, 200, view, 0, inst, NULL );
    edit = CreateWindowExA( WS_EX_TRANSPARENT, "swl transparent resize", "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                            0, 0, 280, 200, dlg, 0, inst, NULL );
    flush( parent );
    show( "start", view, dlg, edit );
    MoveWindow( dlg, 80, 60, 100, 30, FALSE );
    MoveWindow( dlg, 0, 0, 280, 200, FALSE );
    show( "dialog moved, no repaint", view, dlg, edit );
    MoveWindow( edit, 0, 0, 100, 30, TRUE );
    show( "editor smaller, repaint", view, dlg, edit );
    MoveWindow( edit, 0, 0, 280, 200, FALSE );
    show( "editor larger again, no repaint", view, dlg, edit );
    InvalidateRect( view, &cell, TRUE );
    show( "cell invalidated in the view", view, dlg, edit );
    paints = 0;
    UpdateWindow( edit );
    check( paints > 0, "UpdateWindow paints the editor", &cell );
    DestroyWindow( view );
}

int main(void)
{
    WNDCLASSA wc = { CS_DBLCLKS, proc };
    HWND parent, child;
    int i;

    wc.hInstance = GetModuleHandleA( NULL );
    wc.hCursor = LoadCursorA( 0, (char *)IDC_ARROW );
    wc.lpszClassName = "swl transparent resize";
    RegisterClassA( &wc );
    parent = CreateWindowExA( WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, wc.lpszClassName, "", WS_POPUP | WS_BORDER,
                              60, 60, 300, 220, 0, 0, wc.hInstance, NULL );
    ShowWindow( parent, SW_SHOWNOACTIVATE );
    for (i = 0; i < 2; i++)
    {
        printf( "%s child\n", i ? "transparent" : "normal" );
        child = CreateWindowExA( i ? WS_EX_TRANSPARENT : 0, wc.lpszClassName, "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                                 10, 10, 200, 150, parent, 0, wc.hInstance, NULL );
        flush( parent );
        test( parent, child, 10, 10, 100, 60, 0, i, "smaller" );
        test( parent, child, 30, 30, 200, 150, 0, 0, "moved" );
        test( parent, child, 10, 10, 100, 60, SWP_NOREDRAW, 0, "smaller, SWP_NOREDRAW" );
        test( parent, child, 10, 10, 200, 150, 0, 0, "same place" );
        test( parent, child, 10, 10, 250, 180, 0, i ? 1 : -1, "larger" );
        DestroyWindow( child );
    }
    sequence( parent );
    DestroyWindow( parent );
    printf( "%d failures\n", failures );
    return !!failures;
}
