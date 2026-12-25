/* Test: a window that is shown or raised with HWND_TOP comes out above the other windows of the same owner,
 * also when the owner is topmost. SOLIDWORKS' small toolbar in the model view is topmost: the tooltip of its
 * Appearances button covered the first line of the menu that the button opens.
 * x86_64-w64-mingw32-gcc -municode -mwindows -o test_topmost_popups.exe test_topmost_popups.c -lgdi32 */
#include <windows.h>
#include <stdio.h>

static int failures;

static HWND create( const WCHAR *name, DWORD ex_style, HWND owner, int x )
{
    return CreateWindowExW( ex_style | WS_EX_TOOLWINDOW, L"topmost popups", name, WS_POPUP, x, 100, 200, 150, owner,
                            0, GetModuleHandleW( NULL ), NULL );
}

/* the windows of this program from the top to the bottom */
static BOOL CALLBACK add_name( HWND hwnd, LPARAM lparam )
{
    WCHAR class[32], name[16], *order = (WCHAR *)lparam;

    if (!GetClassNameW( hwnd, class, 32 ) || wcscmp( class, L"topmost popups" ) || !IsWindowVisible( hwnd )) return TRUE;
    GetWindowTextW( hwnd, name, 16 );
    if (*order) wcscat( order, L" " );
    wcscat( order, name );
    if (GetWindowLongW( hwnd, GWL_EXSTYLE ) & WS_EX_TOPMOST) wcscat( order, L"*" );
    return TRUE;
}

static void check( const char *step, const WCHAR *expected )
{
    WCHAR order[256] = L"";

    EnumWindows( add_name, (LPARAM)order );
    if (wcscmp( order, expected )) failures++;
    printf( "%s: %ls%s\n", step, order, wcscmp( order, expected ) ? " FAILED" : "" );
    if (wcscmp( order, expected )) printf( "    expected: %ls\n", expected );
    fflush( stdout );
}

int WINAPI wWinMain( HINSTANCE instance, HINSTANCE prev, WCHAR *cmdline, int show )
{
    const UINT keep = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
    WNDCLASSW cls = { .lpfnWndProc = DefWindowProcW, .hInstance = instance, .lpszClassName = L"topmost popups",
                      .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1) };
    HWND other, bar, tip, menu;

    RegisterClassW( &cls );
    /* '*' = topmost */
    other = create( L"other", 0, 0, 100 );
    ShowWindow( other, SW_SHOWNA );
    bar = create( L"bar", WS_EX_TOPMOST, 0, 120 );
    ShowWindow( bar, SW_SHOWNA );
    tip = create( L"tip", WS_EX_TOPMOST, bar, 140 );
    SetWindowPos( tip, HWND_TOP, 0, 0, 0, 0, keep | SWP_SHOWWINDOW );
    check( "tip shown", L"tip* bar* other" );

    menu = create( L"menu", 0, bar, 160 );
    SetWindowPos( menu, HWND_TOP, 0, 0, 0, 0, keep | SWP_SHOWWINDOW );
    check( "menu shown", L"menu* tip* bar* other" );
    SetWindowPos( tip, HWND_TOP, 0, 0, 0, 0, keep );
    check( "tip raised", L"tip* menu* bar* other" );
    SetWindowPos( menu, HWND_TOP, 0, 0, 0, 0, keep );
    check( "menu raised", L"menu* tip* bar* other" );
    SetWindowPos( tip, HWND_TOPMOST, 0, 0, 0, 0, keep );
    check( "tip raised with HWND_TOPMOST", L"tip* menu* bar* other" );

    /* the owner takes its windows along and stays below them */
    SetWindowPos( bar, HWND_TOP, 0, 0, 0, 0, keep );
    check( "bar raised", L"tip* menu* bar* other" );

    /* without topmost windows */
    DestroyWindow( bar );
    bar = create( L"bar", 0, 0, 120 );
    ShowWindow( bar, SW_SHOWNA );
    tip = create( L"tip", 0, bar, 140 );
    SetWindowPos( tip, HWND_TOP, 0, 0, 0, 0, keep | SWP_SHOWWINDOW );
    menu = create( L"menu", 0, bar, 160 );
    SetWindowPos( menu, HWND_TOP, 0, 0, 0, 0, keep | SWP_SHOWWINDOW );
    check( "not topmost, menu shown", L"menu tip bar other" );
    SetWindowPos( tip, HWND_TOP, 0, 0, 0, 0, keep );
    check( "not topmost, tip raised", L"tip menu bar other" );

    printf( "%s\n", failures ? "FAILED" : "PASS" );
    return failures != 0;
}
