/* The name of the theme's color scheme. WPF looks for its styles by the names of the theme and the color scheme, which
 * are "Aero" and "NormalColor" on Windows. Wine called the scheme "Blue", and WPF used its Windows 95 look, for example
 * for the scroll bar of the Plane page. The registry of a prefix still has the old name, so it must work, too.
 *
 * Exit status 0 if everything is right.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o test_theme_name.exe test_theme_name.c -luxtheme */
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>

typedef struct { WCHAR name[MAX_PATH + 1], display[MAX_PATH + 1], tooltip[MAX_PATH + 1]; } THEMENAMES;

static HRESULT (WINAPI *open_file)( const WCHAR *, const WCHAR *, const WCHAR *, HANDLE *, DWORD );
static HRESULT (WINAPI *close_file)( HANDLE );
static HRESULT (WINAPI *enum_colors)( const WCHAR *, const WCHAR *, DWORD, THEMENAMES *, DWORD );
static int failures;

static void check( BOOL ok, const char *what )
{
    printf( "%s %s\n", ok ? "ok  " : "FAIL", what );
    if (!ok) failures++;
}

static BOOL can_open( const WCHAR *file, const WCHAR *color )
{
    HANDLE theme;

    if (open_file( file, color, NULL, &theme, 0 )) return FALSE;
    close_file( theme );
    return TRUE;
}

int main( void )
{
    WCHAR file[MAX_PATH] = L"", color[64] = L"", size[64] = L"", *name;
    HMODULE uxtheme = GetModuleHandleA( "uxtheme" );
    THEMENAMES names;
    HTHEME theme;

    open_file = (void *)GetProcAddress( uxtheme, MAKEINTRESOURCEA(2) );
    close_file = (void *)GetProcAddress( uxtheme, MAKEINTRESOURCEA(3) );
    enum_colors = (void *)GetProcAddress( uxtheme, MAKEINTRESOURCEA(9) );

    check( IsThemeActive(), "a theme is active" );
    check( !GetCurrentThemeName( file, MAX_PATH, color, 64, size, 64 ), "it has a name" );
    printf( "     %ls, %ls, %ls\n", file, color, size );
    name = wcsrchr( file, '\\' );
    check( name && !wcsicmp( name + 1, L"aero.msstyles" ), "the theme is Aero" );
    check( !wcscmp( color, L"NormalColor" ), "the color scheme is NormalColor" );
    check( !enum_colors( file, NULL, 0, &names, 0 ) && !wcscmp( names.name, L"NormalColor" ),
           "the theme lists this color scheme" );
    check( enum_colors( file, NULL, 1, &names, 0 ) != S_OK, "the theme has no other one" );
    check( can_open( file, L"NormalColor" ), "the theme opens with this color scheme" );
    check( can_open( file, L"Blue" ), "the theme opens with the old name" );
    check( !can_open( file, L"Other" ), "the theme does not open with a wrong name" );
    theme = OpenThemeData( 0, L"SCROLLBAR" );
    check( theme != 0, "the theme has a scroll bar" );
    if (theme) CloseThemeData( theme );
    printf( "%d failures\n", failures );
    return failures != 0;
}
