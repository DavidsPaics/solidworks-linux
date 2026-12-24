/* The rectangle that a toolbar passes with NM_CUSTOMDRAW / CDDS_PREPAINT.
 * SOLIDWORKS fills the background of its toolbars in this rectangle. When a program passes its
 * own DC, Windows gives it the whole client area, and Wine gave only the area of the buttons:
 * the shortcut bar (S key) had a white square after its last button.
 * The expected values are from Windows 11 build 26300.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_toolbar_prepaint.exe test_toolbar_prepaint.c -luser32 -lgdi32
 * Run it without an argument for comctl32 5.82, and with "6" for version 6. */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>

static const char manifest[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
    "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\""
    " version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
    "</dependentAssembly></dependency></assembly>\n";

static const RECT whole = {0, 0, 318, 72}, part = {60, 5, 100, 15};
static RECT prepaint;
static int count, failures;

static LRESULT CALLBACK parent_proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    NMTBCUSTOMDRAW *draw = (NMTBCUSTOMDRAW *)lp;

    if (msg == WM_NOTIFY && draw->nmcd.hdr.code == NM_CUSTOMDRAW)
    {
        if (draw->nmcd.dwDrawStage == CDDS_PREPAINT)
        {
            prepaint = draw->nmcd.rc;
            count++;
        }
        return CDRF_DODEFAULT;
    }
    return DefWindowProcA( hwnd, msg, wp, lp );
}

static void check( const char *what, const RECT *expect )
{
    BOOL good = count == 1 && EqualRect( &prepaint, expect );

    printf( "%s: %s: (%ld,%ld)-(%ld,%ld), %d notifications\n", good ? "ok  " : "FAIL", what,
            prepaint.left, prepaint.top, prepaint.right, prepaint.bottom, count );
    if (!good) failures++;
    count = 0;
    SetRectEmpty( &prepaint );
}

static void test_toolbar( const char *name, DWORD style, BOOL v6 )
{
    TBBUTTON button = { I_IMAGENONE, 100, TBSTATE_ENABLED };
    HWND parent, toolbar;
    HBITMAP bitmap;
    HDC dc, mem;
    MSG msg;
    int i;

    printf( "%s:\n", name );
    parent = CreateWindowExA( WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, "toolbar_prepaint", "",
                              WS_POPUP | WS_BORDER | WS_VISIBLE, 100, 100, 360, 120, 0, 0, 0, 0 );
    toolbar = CreateWindowExA( 0, TOOLBARCLASSNAMEA, NULL, WS_CHILD | WS_VISIBLE | style, 0, 0, 318, 72,
                               parent, (HMENU)1, GetModuleHandleA( NULL ), NULL );
    SendMessageA( toolbar, TB_BUTTONSTRUCTSIZE, sizeof(button), 0 );
    SendMessageA( toolbar, TB_SETBUTTONSIZE, 0, MAKELONG( 36, 36 ) );
    for (i = 0; i < 5; i++, button.idCommand++) SendMessageA( toolbar, TB_ADDBUTTONSA, 1, (LPARAM)&button );
    SetWindowPos( toolbar, 0, 0, 0, 318, 72, SWP_NOZORDER | SWP_NOACTIVATE );
    while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageA( &msg );

    dc = GetDC( toolbar );
    mem = CreateCompatibleDC( dc );
    bitmap = CreateCompatibleBitmap( dc, 400, 200 );
    SelectObject( mem, bitmap );
    ReleaseDC( toolbar, dc );
    count = 0;

    InvalidateRect( toolbar, NULL, TRUE );
    UpdateWindow( toolbar );
    check( "WM_PAINT, everything invalid", &whole );
    InvalidateRect( toolbar, &part, TRUE );
    UpdateWindow( toolbar );
    check( "WM_PAINT, a part invalid", v6 ? &part : &whole );
    SendMessageA( toolbar, WM_PAINT, (WPARAM)mem, 0 );
    check( "WM_PAINT with a DC", &whole );
    SendMessageA( toolbar, WM_PRINTCLIENT, (WPARAM)mem, PRF_CLIENT );
    check( "WM_PRINTCLIENT", &whole );

    DeleteDC( mem );
    DeleteObject( bitmap );
    DestroyWindow( parent );
}

static BOOL use_version_6(void)
{
    ACTCTXA context = { sizeof(context) };
    char path[MAX_PATH];
    ULONG_PTR cookie;
    DWORD written;
    HANDLE file, handle;

    GetTempPathA( sizeof(path), path );
    lstrcatA( path, "swl-toolbar-prepaint.manifest" );
    file = CreateFileA( path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL );
    WriteFile( file, manifest, sizeof(manifest) - 1, &written, NULL );
    CloseHandle( file );
    context.lpSource = path;
    handle = CreateActCtxA( &context );
    DeleteFileA( path );
    return handle != INVALID_HANDLE_VALUE && ActivateActCtx( handle, &cookie );
}

int main( int argc, char **argv )
{
    WNDCLASSA class = { 0, parent_proc };
    void (WINAPI *init_controls)(void);
    BOOL v6 = argc > 1;

    if (v6 && !use_version_6())
    {
        printf( "FAIL: could not select comctl32 6\n" );
        return 1;
    }
    init_controls = (void *)GetProcAddress( LoadLibraryA( "comctl32.dll" ), "InitCommonControls" );
    init_controls();
    class.hInstance = GetModuleHandleA( NULL );
    class.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    class.lpszClassName = "toolbar_prepaint";
    RegisterClassA( &class );

    test_toolbar( "horizontal", CCS_NORESIZE | CCS_NOPARENTALIGN | CCS_NODIVIDER | TBSTYLE_FLAT, v6 );
    test_toolbar( "vertical, as in SOLIDWORKS",
                  CCS_VERT | CCS_NORESIZE | CCS_NOPARENTALIGN | CCS_NODIVIDER | TBSTYLE_FLAT, v6 );
    test_toolbar( "transparent",
                  CCS_NORESIZE | CCS_NOPARENTALIGN | CCS_NODIVIDER | TBSTYLE_FLAT | TBSTYLE_TRANSPARENT, v6 );
    printf( "%d failures\n", failures );
    return failures != 0;
}
