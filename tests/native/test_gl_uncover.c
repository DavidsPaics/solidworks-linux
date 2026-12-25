/* An OpenGL view in a child window has its picture again after another window covered it.
 * SOLIDWORKS draws the model in such a view and doesn't draw it again when a menu or a dialog goes away. Without
 * a compositor the X server drops the covered part, and the menu stayed visible in the model.
 * The test reads the screen, so it needs a visible desktop.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o test_gl_uncover.exe test_gl_uncover.c -lopengl32 -lgdi32 -luser32 */
#include <windows.h>
#include <GL/gl.h>
#include <stdio.h>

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

static LRESULT CALLBACK view_proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) ValidateRect( hwnd, NULL );  /* like SOLIDWORKS: the program draws when the model changes */
    return DefWindowProcA( hwnd, msg, wp, lp );
}

static void check( const char *what, HWND view, int x, int y, COLORREF want )
{
    POINT pos = { x, y };
    HDC screen = GetDC( 0 );
    COLORREF got;

    ClientToScreen( view, &pos );
    got = GetPixel( screen, pos.x, pos.y );
    ReleaseDC( 0, screen );
    if (got != want) failures++;
    printf( "%s %s: %06lx, expected %06lx\n", got == want ? "ok  " : "FAIL", what, got, want );
}

static void draw( HWND view, HDC dc, float red, float green, float blue )
{
    glClearColor( red, green, blue, 1 );
    glClear( GL_COLOR_BUFFER_BIT );
    SwapBuffers( dc );
    glFinish();
    pump( 150 );
}

static HWND cover( HWND owner, int x, int y, int cx, int cy )
{
    POINT pos = { x, y };
    HWND hwnd;

    ClientToScreen( owner, &pos );
    hwnd = CreateWindowExA( WS_EX_TOOLWINDOW | WS_EX_TOPMOST, "cover", "", WS_POPUP, pos.x, pos.y, cx, cy, owner, 0, 0, 0 );
    ShowWindow( hwnd, SW_SHOWNA );
    UpdateWindow( hwnd );
    pump( 200 );
    return hwnd;
}

int main(void)
{
    PIXELFORMATDESCRIPTOR pfd = { sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 24 };
    const COLORREF green = RGB( 0, 255, 0 ), blue = RGB( 0, 0, 255 ), red = RGB( 255, 0, 0 ), white = RGB( 255, 255, 255 );
    WNDCLASSA view_class = { .style = CS_OWNDC, .lpfnWndProc = view_proc, .lpszClassName = "view" };
    WNDCLASSA cover_class = { .lpfnWndProc = DefWindowProcA, .lpszClassName = "cover", .hbrBackground = CreateSolidBrush( red ) };
    WNDCLASSA frame_class = { .lpfnWndProc = DefWindowProcA, .lpszClassName = "frame", .hbrBackground = CreateSolidBrush( white ) };
    HWND frame, view, menu;
    int i;
    HDC dc;

    RegisterClassA( &view_class );
    RegisterClassA( &cover_class );
    RegisterClassA( &frame_class );
    frame = CreateWindowA( "frame", "uncover", WS_POPUP | WS_CLIPCHILDREN | WS_VISIBLE, 50, 50, 500, 400, 0, 0, 0, 0 );
    view = CreateWindowA( "view", "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 100, 50, 350, 300, frame, 0, 0, 0 );
    dc = GetDC( view );
    SetPixelFormat( dc, ChoosePixelFormat( dc, &pfd ), &pfd );
    wglMakeCurrent( dc, wglCreateContext( dc ) );
    pump( 300 );
    draw( view, dc, 0, 1, 0 );
    check( "the view shows its picture", view, 100, 100, green );

    menu = cover( view, -50, 50, 200, 150 );
    check( "a window covers the view", view, 100, 100, red );
    DestroyWindow( menu );
    pump( 300 );
    check( "uncovered: the view", view, 100, 100, green );
    check( "uncovered: beside the view", view, -20, 100, white );

    menu = cover( view, 10, 10, 120, 100 );
    for (i = 1; i <= 8; i++)
    {
        SetWindowPos( menu, 0, 200 + i * 20, 120 + i * 15, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE );
        pump( 30 );
    }
    pump( 200 );
    check( "a window was moved over the view: the old place", view, 20, 20, green );
    check( "a window was moved over the view: on its way", view, 90, 60, green );
    DestroyWindow( menu );
    pump( 200 );

    draw( view, dc, 0, 0, 1 );
    menu = cover( view, 50, 50, 100, 100 );
    DestroyWindow( menu );
    pump( 300 );
    check( "the newest picture comes back", view, 100, 100, blue );

    ShowWindow( view, SW_HIDE );
    pump( 200 );
    menu = cover( view, 50, 50, 100, 100 );
    DestroyWindow( menu );
    pump( 300 );
    check( "a hidden view stays hidden", view, 100, 100, white );

    printf( "%d failures\n", failures );
    return failures != 0;
}
