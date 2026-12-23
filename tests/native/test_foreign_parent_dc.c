/* Checks the drawing area of a window whose parent belongs to another process (patch 0081).
 * A web page in SOLIDWORKS is such a window. When SOLIDWORKS hides or moves the parent, the
 * browser must not draw at the old place.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -o t.exe test_foreign_parent_dc.c -lgdi32 -luser32
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static HANDLE ready, go;
static int failures;

static void pump( DWORD ms )
{
    DWORD end = GetTickCount() + ms;
    MSG msg;

    do
    {
        while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageA( &msg );
        Sleep( 5 );
    } while ((int)(end - GetTickCount()) > 0);
}

/* handles messages, because the other process may send some */
static BOOL wait_event( HANDLE event )
{
    int i;
    for (i = 0; i < 2000; i++)
    {
        if (!WaitForSingleObject( event, 0 )) return TRUE;
        pump( 5 );
    }
    return FALSE;
}

static void check( HWND hwnd, const char *step, BOOL visible )
{
    HDC hdc = GetDC( hwnd );
    POINT origin = {0}, pos = {0};
    RECT box;
    int type = GetClipBox( hdc, &box );
    BOOL ok;

    GetDCOrgEx( hdc, &origin );
    ClientToScreen( hwnd, &pos );
    ReleaseDC( hwnd, hdc );
    if (visible) ok = type == SIMPLEREGION && origin.x == pos.x && origin.y == pos.y;
    else ok = type == NULLREGION;
    printf( "%s: region %d, origin %ld,%ld, window %ld,%ld: %s\n", step, type, origin.x, origin.y, pos.x, pos.y,
            ok ? "OK" : "WRONG" );
    fflush( stdout );
    if (!ok) failures++;
}

static int child_process( HWND parent )
{
    static const struct { const char *name; BOOL visible; } steps[] =
        {{"first", TRUE}, {"parent moved", TRUE}, {"parent hidden", FALSE}, {"parent shown", TRUE}};
    HWND hwnd = CreateWindowA( "static", "", WS_CHILD | WS_VISIBLE, 0, 0, 100, 100, parent, 0, 0, 0 );
    unsigned int i;

    if (!hwnd) return 100;
    pump( 300 );  /* paint now, because painting refreshes the drawing area */
    for (i = 0; i < ARRAYSIZE(steps); i++)
    {
        if (!wait_event( go )) return 101;
        check( hwnd, steps[i].name, steps[i].visible );
        SetEvent( ready );
    }
    DestroyWindow( hwnd );
    return failures;
}

int main( int argc, char **argv )
{
    char path[MAX_PATH], cmd[MAX_PATH + 40];
    STARTUPINFOA si = {sizeof(si)};
    PROCESS_INFORMATION pi;
    HWND top, frame;
    DWORD code = 102;
    int i;

    ready = CreateEventA( NULL, FALSE, FALSE, "foreign_parent_ready" );
    go = CreateEventA( NULL, FALSE, FALSE, "foreign_parent_go" );
    if (argc > 1) return child_process( (HWND)(ULONG_PTR)strtoul( argv[1], NULL, 16 ) );

    top = CreateWindowA( "static", "foreign parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 400, 300, 0, 0, 0, 0 );
    frame = CreateWindowA( "static", "", WS_CHILD | WS_VISIBLE, 10, 10, 200, 200, top, 0, 0, 0 );
    pump( 300 );
    GetModuleFileNameA( NULL, path, sizeof(path) );
    sprintf( cmd, "\"%s\" %lx", path, (unsigned long)(ULONG_PTR)frame );
    if (!CreateProcessA( NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi )) return 103;

    for (i = 0; i < 4; i++)
    {
        if (i == 1) SetWindowPos( frame, 0, 60, 40, 0, 0, SWP_NOSIZE | SWP_NOZORDER );
        if (i == 2) ShowWindow( frame, SW_HIDE );
        if (i == 3) ShowWindow( frame, SW_SHOW );
        SetEvent( go );
        if (!wait_event( ready )) break;
    }
    for (i = 0; i < 400 && WaitForSingleObject( pi.hProcess, 0 ); i++) pump( 10 );
    GetExitCodeProcess( pi.hProcess, &code );
    printf( "%s\n", code ? "FAIL" : "PASS" );
    return code != 0;
}
