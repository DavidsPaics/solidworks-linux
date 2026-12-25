/* Ctrl+A in edit controls: the edit control of comctl32 version 6 selects everything on the character 1, also when Ctrl
 * isn't held, and ignores the key itself. The one of user32 does nothing. Checked on Windows 11.
 * SOLIDWORKS' tables pass only the character to the edit control, so Ctrl+A did nothing in them.
 *
 * Exit status 0 if everything is right. Shows a few edit controls for a moment.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o test_edit_ctrl_a.exe test_edit_ctrl_a.c */
#include <windows.h>
#include <stdio.h>

static const char manifest[] =
    "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
    "<assemblyIdentity type=\"win32\" name=\"test\" version=\"1.0.0.0\"/>"
    "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" "
    "version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
    "</dependentAssembly></dependency></assembly>";

static int failures;

static void set_ctrl( BOOL down )
{
    BYTE keys[256];

    GetKeyboardState( keys );
    keys[VK_CONTROL] = keys[VK_LCONTROL] = down ? 0x80 : 0;
    SetKeyboardState( keys );
}

static void run( const char *what, DWORD style, BOOL v6 )
{
    static const struct { const char *name; UINT msg; WPARAM wp; } tests[] =
    {
        { "WM_KEYDOWN 'A'", WM_KEYDOWN, 'A' },
        { "WM_CHAR 1", WM_CHAR, 1 },
    };
    unsigned int i, ctrl;

    for (i = 0; i < 2; i++) for (ctrl = 0; ctrl < 2; ctrl++)
    {
        HWND edit = CreateWindowExA( 0, "Edit", "some text", WS_POPUP | WS_VISIBLE | style, 100, 100, 200, 60, 0, 0, 0, NULL );
        DWORD start = 99, end = 99;
        LRESULT ret;
        char text[50];
        BOOL ok;

        SetFocus( edit );
        SendMessageA( edit, EM_SETSEL, 2, 2 );
        set_ctrl( ctrl );
        ret = SendMessageA( edit, tests[i].msg, tests[i].wp, 0x1e0001 );
        set_ctrl( FALSE );
        SendMessageA( edit, EM_GETSEL, (WPARAM)&start, (LPARAM)&end );
        GetWindowTextA( edit, text, sizeof(text) );
        ok = (v6 && tests[i].msg == WM_CHAR ? start == 0 && end == 9 : start == 2 && end == 2) && !strcmp( text, "some text" );
        if (!ok) failures++;
        printf( "%s %-14s %-14s Ctrl %u: selection %lu-%lu, returns %d, text \"%s\"\n", ok ? "ok  " : "FAIL", what, tests[i].name,
                ctrl, start, end, (int)ret, text );
        DestroyWindow( edit );
    }
}

int main( void )
{
    char path[MAX_PATH], dir[MAX_PATH];
    ACTCTXA ctx = { sizeof(ctx) };
    ULONG_PTR cookie;
    HANDLE file, act;
    DWORD n;

    run( "v5 single line", ES_AUTOHSCROLL, FALSE );
    run( "v5 multiline", ES_MULTILINE, FALSE );
    GetTempPathA( sizeof(dir), dir );
    GetTempFileNameA( dir, "man", 0, path );
    file = CreateFileA( path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, 0 );
    WriteFile( file, manifest, sizeof(manifest) - 1, &n, NULL );
    CloseHandle( file );
    ctx.lpSource = path;
    act = CreateActCtxA( &ctx );
    if (act == INVALID_HANDLE_VALUE || !ActivateActCtx( act, &cookie )) printf( "no activation context: %lu\n", GetLastError() );
    LoadLibraryA( "comctl32.dll" );
    run( "v6 single line", ES_AUTOHSCROLL, TRUE );
    run( "v6 multiline", ES_MULTILINE, TRUE );
    DeleteFileA( path );
    printf( "%d failures\n", failures );
    return !!failures;
}
