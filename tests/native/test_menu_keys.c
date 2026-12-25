/* Keys while a menu is open: Windows sends them to the window of the menu, and that window decides what happens. Checked
 * on Windows 11. SOLIDWORKS replaces the window procedure of the list under the command search and passes the keys on to
 * the search box. Wine handled them inside the menu loop, so Backspace, Space, Ctrl+A and Left did nothing there.
 *
 * Exit status 0 if everything is right. Shows small menus for a few seconds; needs no input.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o test_menu_keys.exe test_menu_keys.c */
#include <windows.h>
#include <stdio.h>
#include <string.h>

/* M = window of the menu, S = window of the submenu; key or char and its code; then what the owner is told */
static const struct { const char *name; UINT vk; BOOL ctrl; const char *menu, *submenu, *swallowed; } keys[] =
{
    { "a",         'A',       FALSE, "Mchar61 menuchar61 ", "Schar61 menuchar61 ", "Mchar61 " },
    { "z",         'Z',       FALSE, "Mchar7a select12 end", "Schar7a menuchar7a ", "Mchar7a " },
    { "Ctrl+A",    'A',       TRUE,  "Mchar01 menuchar01 ", "Schar01 menuchar01 ", "Mchar01 " },
    { "Space",     VK_SPACE,  FALSE, "Mchar20 menuchar20 ", "Schar20 menuchar20 ", "Mchar20 " },
    { "Backspace", VK_BACK,   FALSE, "Mchar08 menuchar08 ", "Schar08 menuchar08 ", "Mchar08 " },
    { "Enter",     VK_RETURN, FALSE, "Mkey0d end", "Skey0d end", "Mkey0d " },
    { "Escape",    VK_ESCAPE, FALSE, "Mkey1b end", "Skey1b ", "Mkey1b " },
    { "Left",      VK_LEFT,   FALSE, "Mkey25 ", "Skey25 Mkey25 ", "Mkey25 " },
    { "Right",     VK_RIGHT,  FALSE, "Mkey27 ", "Skey27 Mkey27 ", "Mkey27 " },
    { "Home",      VK_HOME,   FALSE, "", "", "" },
    { "Delete",    VK_DELETE, FALSE, "", "", "" },
    { "Down",      VK_DOWN,   FALSE, "Mkey28 select10 ", "Skey28 select21 ", "Mkey28 " },
};

static HWND owner, menu_window, submenu_window;
static WNDPROC menu_proc;
static BOOL swallow, open_submenu, ctrl;
static int step, failures;
static UINT vk;
static char events[200];

static void add( const char *format, UINT value )
{
    size_t len = strlen( events );
    snprintf( events + len, sizeof(events) - len, format, value );
}

static void set_ctrl( BOOL down )
{
    BYTE state[256];

    GetKeyboardState( state );
    state[VK_CONTROL] = state[VK_LCONTROL] = down ? 0x80 : 0;
    SetKeyboardState( state );
}

static void press( UINT key )
{
    PostMessageA( owner, WM_KEYDOWN, key, 1 | MapVirtualKeyA( key, 0 ) << 16 );
    PostMessageA( owner, WM_KEYUP, key, 0xc0000001 | MapVirtualKeyA( key, 0 ) << 16 );
}

static LRESULT CALLBACK new_menu_proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    if (msg == WM_KEYDOWN || msg == WM_CHAR)
    {
        add( hwnd == submenu_window ? "S" : "M", 0 );
        add( msg == WM_CHAR ? "char%02x " : "key%02x ", wp );
        if (swallow) return 0;
    }
    return CallWindowProcA( menu_proc, hwnd, msg, wp, lp );
}

static BOOL CALLBACK attach( HWND hwnd, LPARAM lp )
{
    char name[20];

    GetClassNameA( hwnd, name, sizeof(name) );
    if (strcmp( name, "#32768" ) || hwnd == menu_window || hwnd == submenu_window) return TRUE;
    if (!menu_window) menu_window = hwnd;
    else submenu_window = hwnd;
    menu_proc = (WNDPROC)SetWindowLongPtrA( hwnd, GWLP_WNDPROC, (LONG_PTR)new_menu_proc );
    return TRUE;
}

static LRESULT CALLBACK owner_proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    switch (msg)
    {
    case WM_TIMER:
        switch (step++)
        {
        case 0:
            if (!open_submenu) break;
            press( VK_DOWN );
            press( VK_RIGHT );
            break;
        case 1:
            EnumThreadWindows( GetCurrentThreadId(), attach, 0 );
            break;
        case 2:
            events[0] = 0;
            if (ctrl) set_ctrl( TRUE );
            press( vk );
            break;
        case 4:
            set_ctrl( FALSE );
            step = 100;
            EndMenu();
            break;
        }
        return 0;
    case WM_INITMENUPOPUP:
        EnumThreadWindows( GetCurrentThreadId(), attach, 0 );
        return 0;
    case WM_MENUCHAR:
        add( "menuchar%02x ", LOWORD(wp) );
        return MAKELRESULT( 0, MNC_IGNORE );
    case WM_MENUSELECT:
        /* closing a submenu also reports the item it belongs to, which isn't tested here */
        if (HIWORD(wp) != 0xffff && !(HIWORD(wp) & MF_POPUP)) add( "select%u ", LOWORD(wp) );
        return 0;
    }
    return DefWindowProcA( hwnd, msg, wp, lp );
}

static void run( const char *title, BOOL with_submenu, BOOL swallow_keys )
{
    unsigned int i;
    MSG msg;

    for (i = 0; i < ARRAYSIZE(keys); i++)
    {
        const char *expected = with_submenu ? keys[i].submenu : swallow_keys ? keys[i].swallowed : keys[i].menu;
        HMENU menu = CreatePopupMenu(), submenu = CreatePopupMenu();
        BOOL ok;

        AppendMenuA( submenu, MF_STRING, 20, "one" );
        AppendMenuA( submenu, MF_STRING, 21, "two" );
        if (with_submenu) AppendMenuA( menu, MF_POPUP, (UINT_PTR)submenu, "more" );
        else AppendMenuA( menu, MF_STRING, 10, "one" );
        AppendMenuA( menu, MF_STRING, 11, "two" );
        AppendMenuA( menu, MF_STRING, 12, "&z three" );

        step = 0; events[0] = 0; menu_window = submenu_window = 0;
        vk = keys[i].vk; ctrl = keys[i].ctrl; swallow = swallow_keys; open_submenu = with_submenu;
        SetTimer( owner, 1, 30, NULL );
        TrackPopupMenu( menu, TPM_RETURNCMD, 400, 300, 0, owner, NULL );
        KillTimer( owner, 1 );
        if (step < 100) add( "end", 0 );
        set_ctrl( FALSE );
        while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageA( &msg );

        if (!(ok = !strcmp( events, expected ))) failures++;
        printf( "%-4s %s, %s: %s", ok ? "ok" : "FAIL", title, keys[i].name, events[0] ? events : "nothing" );
        if (ok) printf( "\n" );
        else printf( "  (Windows: %s)\n", expected[0] ? expected : "nothing" );
        DestroyMenu( menu );
        if (!with_submenu) DestroyMenu( submenu );
    }
}

int main(void)
{
    WNDCLASSA wc = { 0 };

    setvbuf( stdout, NULL, _IONBF, 0 );
    wc.lpfnWndProc = owner_proc;
    wc.lpszClassName = "menu keys test";
    RegisterClassA( &wc );
    owner = CreateWindowA( wc.lpszClassName, "", WS_POPUP, 0, 0, 10, 10, 0, 0, 0, NULL );

    run( "menu", FALSE, FALSE );
    run( "submenu", TRUE, FALSE );
    run( "menu that swallows the keys", FALSE, TRUE );

    printf( "%d failures\n", failures );
    return failures != 0;
}
