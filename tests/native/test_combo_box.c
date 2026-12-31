/* Test combo boxes, plain (user32) and themed (comctl32 version 6): their text field, and which entry stays chosen
 * when the list closes.
 *
 * Whenever the focus comes in, also by a click, all the text is selected, so typing replaces it. When the focus
 * leaves, nothing is selected. Typed text never chooses an entry: the program is told that no entry is chosen,
 * and the list only moves to the first match.
 *
 * The pointer marks entries of the open list without choosing them. Escape, or a click beside the list, brings
 * back the entry chosen before. Enter chooses the marked one and tells the program.
 *
 * Exit code 0 when everything is as on Windows. */
#include <windows.h>
#include <stdio.h>

static HWND parent, combo, edit, other;
static char events[200];
static int failures;

static void check( BOOL ok, const char *what )
{
    int start = -1, end = -1;
    char text[40];

    SendMessageA( edit, EM_GETSEL, (WPARAM)&start, (LPARAM)&end );
    GetWindowTextA( edit, text, sizeof(text) );
    if (ok) printf( "ok: %s\n", what );
    else printf( "FAIL: %s: \"%s\" selection %d-%d item %d, events:%s\n", what, text, start, end,
                 (int)SendMessageA( combo, CB_GETCURSEL, 0, 0 ), events );
    if (!ok) failures++;
}

static LRESULT CALLBACK parent_proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    if (msg == WM_COMMAND && lp && (HWND)lp == combo)
    {
        const char *name = NULL;

        switch (HIWORD(wp))
        {
        case CBN_EDITUPDATE: name = "editupdate"; break;
        case CBN_EDITCHANGE: name = "editchange"; break;
        case CBN_SELCHANGE: name = "selchange"; break;
        case CBN_SELENDOK: name = "selendok"; break;
        case CBN_SELENDCANCEL: name = "selendcancel"; break;
        case CBN_CLOSEUP: name = "closeup"; break;
        }
        if (name && strlen( events ) < sizeof(events) - 30)
            sprintf( events + strlen( events ), " %s(%d)", name, (int)SendMessageA( combo, CB_GETCURSEL, 0, 0 ) );
    }
    return DefWindowProcA( hwnd, msg, wp, lp );
}

static BOOL selected( int start, int end )
{
    int s = -1, e = -1;

    SendMessageA( edit, EM_GETSEL, (WPARAM)&s, (LPARAM)&e );
    return s == start && e == end;
}

static BOOL text_is( const char *expect )
{
    char text[40];

    GetWindowTextA( edit, text, sizeof(text) );
    return !strcmp( text, expect );
}

static int item(void) { return SendMessageA( combo, CB_GETCURSEL, 0, 0 ); }

static void type( const char *text )
{
    events[0] = 0;
    while (*text) SendMessageA( edit, WM_CHAR, (BYTE)*text++, 1 );
}

static void key( UINT vk )
{
    events[0] = 0;
    SendMessageA( edit, WM_KEYDOWN, vk, 1 );
    SendMessageA( edit, WM_KEYUP, vk, 0xc0000001 );
}

/* a mouse message at a character of the text */
static void mouse( UINT msg, WPARAM keys, int pos )
{
    SendMessageA( edit, msg, keys, SendMessageA( edit, EM_POSFROMCHAR, pos, 0 ) + 1 );
}

static void open_list( int start )
{
    SendMessageA( combo, CB_SHOWDROPDOWN, FALSE, 0 );
    SendMessageA( combo, CB_SETCURSEL, start, 0 );
    SendMessageA( combo, CB_SHOWDROPDOWN, TRUE, 0 );
    events[0] = 0;
}

/* a click into the parent window: the mouse belongs to the list as long as it is open */
static void click_beside(void)
{
    HWND capture = GetCapture();
    POINT pt = { 250, 180 };

    events[0] = 0;
    if (!capture) return;
    MapWindowPoints( parent, capture, &pt, 1 );
    SendMessageA( capture, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM( pt.x, pt.y ) );
    if (GetCapture() == capture) SendMessageA( capture, WM_LBUTTONUP, 0, MAKELPARAM( pt.x, pt.y ) );
}

/* the pointer passes the first rows of the list and stops at "row" */
static void hover( HWND list, int row )
{
    int i, height = SendMessageA( list, LB_GETITEMHEIGHT, 0, 0 );

    for (i = 0; i <= row; i++) SendMessageA( list, WM_MOUSEMOVE, 0, MAKELPARAM( 10 + row - i, height * i + height / 2 ) );
}

static void test_list( DWORD style, const char *name )
{
    COMBOBOXINFO info = { sizeof(info) };
    char what[100];
    HWND target;

    combo = CreateWindowA( "ComboBox", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | CBS_HASSTRINGS | style,
                           10, 10, 200, 150, parent, (HMENU)1, 0, 0 );
    GetComboBoxInfo( combo, &info );
    edit = style == CBS_DROPDOWN ? info.hwndItem : combo;
    target = edit;
    SendMessageA( combo, CB_ADDSTRING, 0, (LPARAM)"one" );
    SendMessageA( combo, CB_ADDSTRING, 0, (LPARAM)"two" );
    SendMessageA( combo, CB_ADDSTRING, 0, (LPARAM)"three" );
    SendMessageA( combo, CB_ADDSTRING, 0, (LPARAM)"four" );
    SetFocus( combo );

    open_list( 0 );
    hover( info.hwndList, 2 );
    sprintf( what, "%s: the pointer marks an entry without telling the program", name );
    check( item() == 2 && !events[0], what );
    SendMessageA( target, WM_KEYDOWN, VK_ESCAPE, 1 );
    SendMessageA( target, WM_CHAR, VK_ESCAPE, 1 );
    sprintf( what, "%s: Escape brings back the entry from before", name );
    check( item() == 0 && !strcmp( events, " selendcancel(2) closeup(0)" ), what );

    open_list( 0 );
    hover( info.hwndList, 2 );
    click_beside();
    sprintf( what, "%s: a click beside the list as well", name );
    check( item() == 0 && !strcmp( events, " selendcancel(2) closeup(0)" ), what );

    open_list( 0 );
    hover( info.hwndList, 2 );
    SetFocus( other );
    sprintf( what, "%s: and losing the focus", name );
    check( item() == 0 && !strcmp( events, " selendcancel(2) closeup(0)" ), what );
    SetFocus( combo );

    open_list( 0 );
    key( VK_DOWN );
    hover( info.hwndList, 3 );
    click_beside();
    sprintf( what, "%s: an entry chosen with the keys stays", name );
    check( item() == 1 && !strcmp( events, " selendcancel(3) closeup(1)" ), what );

    open_list( 0 );
    hover( info.hwndList, 2 );
    SendMessageA( target, WM_KEYDOWN, VK_RETURN, 1 );
    SendMessageA( target, WM_CHAR, VK_RETURN, 1 );
    sprintf( what, "%s: Enter chooses the marked entry and tells the program", name );
    check( item() == 2 && text_is( "three" ) &&
           !strcmp( events, " selendok(2) selendok(2) closeup(2) selchange(2)" ), what );

    open_list( 0 );
    hover( info.hwndList, 3 );
    key( VK_DOWN );
    sprintf( what, "%s: Down on the last entry, marked by the pointer, chooses it", name );
    check( item() == 3 && !strcmp( events, " selchange(3)" ), what );

    open_list( 1 );
    SendMessageA( combo, CB_INSERTSTRING, 0, (LPARAM)"new" );
    hover( info.hwndList, 3 );
    click_beside();
    sprintf( what, "%s: also after a new entry before it", name );
    check( item() == 2, what );
    open_list( 2 );
    SendMessageA( combo, CB_DELETESTRING, 0, 0 );
    hover( info.hwndList, 3 );
    click_beside();
    sprintf( what, "%s: and after removing one", name );
    check( item() == 1, what );

    DestroyWindow( combo );
}

static void test_combo( BOOL themed )
{
    static const char *items[] = { "one", "first", "second", "seven", "third", "last" };
    COMBOBOXINFO info = { sizeof(info) };
    int i;

    printf( "%s combo box\n", themed ? "themed" : "plain" );
    combo = CreateWindowA( "ComboBox", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | CBS_AUTOHSCROLL | CBS_DROPDOWN,
                           10, 10, 200, 150, parent, (HMENU)1, 0, 0 );
    GetComboBoxInfo( combo, &info );
    edit = info.hwndItem;
    for (i = 0; i < ARRAYSIZE(items); i++) SendMessageA( combo, CB_ADDSTRING, 0, (LPARAM)items[i] );

    SetFocus( other );
    SetWindowTextA( combo, "second" );
    for (i = 1; i <= 2; i++)
    {
        SetFocus( combo );
        check( GetFocus() == edit && selected( 0, 6 ), i == 1 ? "focus selects the text" : "also the second time" );
        SendMessageA( edit, EM_SETSEL, 2, 2 );
        SetFocus( other );
        check( selected( 0, 0 ), "nothing is selected without the focus" );
    }

    mouse( WM_LBUTTONDOWN, MK_LBUTTON, 3 );
    check( GetFocus() == edit && selected( 0, 6 ), "the first press into the text selects it" );
    mouse( WM_MOUSEMOVE, MK_LBUTTON, 1 );
    mouse( WM_LBUTTONUP, 0, 1 );
    check( selected( 0, 6 ), "moving during this press changes nothing" );
    mouse( WM_LBUTTONDOWN, MK_LBUTTON, 3 );
    check( selected( 3, 3 ), "the second press sets the cursor" );
    mouse( WM_MOUSEMOVE, MK_LBUTTON, 5 );
    mouse( WM_LBUTTONUP, 0, 5 );
    check( selected( 3, 5 ), "and moving selects" );

    SendMessageA( combo, CB_SETCURSEL, 0, 0 );
    key( VK_DOWN );
    check( text_is( "first" ) && item() == 1 && !strcmp( events, " selendok(1) selchange(1)" ), "Down chooses the next entry" );
    type( "5" );
    check( text_is( "5" ) && item() == -1, "after one typed character no entry is chosen" );
    check( !strcmp( events, themed ? " editupdate(1) editchange(-1)" : " editupdate(1) editchange(1)" ),
           "what the program sees meanwhile" );

    SendMessageA( combo, CB_SETCURSEL, 0, 0 );
    key( VK_UP );
    check( item() == 0 && !events[0], "Up at the first entry reports nothing" );
    SendMessageA( combo, CB_SETCURSEL, ARRAYSIZE(items) - 1, 0 );
    key( VK_DOWN );
    check( item() == ARRAYSIZE(items) - 1 && !events[0], "Down at the last entry reports nothing" );

    open_list( 1 );
    type( "sev" );
    check( text_is( "sev" ) && item() == -1, "typing with the list open chooses nothing" );
    key( VK_DOWN );
    check( text_is( "seven" ) && item() == 3, "Down goes to the entry that matches" );
    click_beside();
    check( text_is( "seven" ) && item() == 3 && !strcmp( events, " selendcancel(3) closeup(3)" ),
           "a click beside the list keeps this entry" );

    open_list( 1 );
    key( VK_DOWN );
    key( VK_F4 );
    check( item() == 2 && !strcmp( events, " selendok(2) closeup(2)" ), "F4 accepts the entry" );

    /* Windows changes the text in this case: Enter empties it, a click completes it to "seven", while the program
     * gets the entry from before. That loses what was typed, so the text stays here, without an entry. */
    open_list( 1 );
    type( "sev" );
    click_beside();
    check( text_is( "sev" ) && item() == -1, "typed text stays after a click beside the list" );
    open_list( 1 );
    type( "sev" );
    SendMessageA( edit, WM_KEYDOWN, VK_RETURN, 1 );
    SendMessageA( edit, WM_CHAR, VK_RETURN, 1 );
    check( text_is( "sev" ) && item() == -1 && !SendMessageA( combo, CB_GETDROPPEDSTATE, 0, 0 ),
           "and after Enter" );

    DestroyWindow( combo );

    test_list( CBS_DROPDOWNLIST, "list only" );
    test_list( CBS_DROPDOWN, "with text field" );
}

static const char manifest[] =
    "<assembly xmlns='urn:schemas-microsoft-com:asm.v1' manifestVersion='1.0'><dependency><dependentAssembly>"
    "<assemblyIdentity type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0'"
    " processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'/>"
    "</dependentAssembly></dependency></assembly>";

int main(void)
{
    ACTCTXA ctx = { sizeof(ctx) };
    char dir[MAX_PATH], path[MAX_PATH];
    WNDCLASSA cls = { 0 };
    ULONG_PTR cookie;
    HANDLE file, act;
    DWORD size;

    setvbuf( stdout, NULL, _IONBF, 0 );
    cls.lpfnWndProc = parent_proc;
    cls.lpszClassName = "combo_text";
    cls.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassA( &cls );
    parent = CreateWindowA( "combo_text", "combo_text", WS_POPUP | WS_VISIBLE, 50, 50, 300, 200, 0, 0, 0, 0 );
    other = CreateWindowA( "Button", "other", WS_CHILD | WS_VISIBLE, 10, 150, 80, 24, parent, 0, 0, 0 );
    SetActiveWindow( parent );

    test_combo( FALSE );

    GetTempPathA( sizeof(dir), dir );
    GetTempFileNameA( dir, "cmb", 0, path );
    file = CreateFileA( path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL );
    WriteFile( file, manifest, sizeof(manifest) - 1, &size, NULL );
    CloseHandle( file );
    ctx.lpSource = path;
    act = CreateActCtxA( &ctx );
    if (act == INVALID_HANDLE_VALUE || !ActivateActCtx( act, &cookie )) check( FALSE, "themed controls" );
    else test_combo( TRUE );
    DeleteFileA( path );

    printf( "%d failures\n", failures );
    return failures != 0;
}
