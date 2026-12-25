/* The background of a tree view whose program set a color with TVM_SETBKCOLOR.
 * SOLIDWORKS gives the tree in the task pane (Appearances, Scenes, and Decals) the Explorer theme
 * and the gray of the pane. Wine painted that tree white, and only the names had the gray behind them.
 * Without a color of its own a tree is white (COLOR_WINDOW), with and without the theme.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o test_tree_background.exe test_tree_background.c -lgdi32 -luser32 */
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <stdio.h>

static const char manifest[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
    "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\""
    " version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
    "</dependentAssembly></dependency></assembly>\n";

static HRESULT (WINAPI *set_theme)( HWND, const WCHAR *, const WCHAR * );
static int failures;

static void check( const char *name, const char *place, HDC dc, int x, int y, COLORREF want )
{
    COLORREF got = GetPixel( dc, x, y );

    if (got != want) failures++;
    printf( "%s %s, %s: %06lx, expected %06lx\n", got == want ? "ok  " : "FAIL", name, place, got, want );
}

static void test_tree( HWND parent, const char *name, DWORD style, BOOL explorer, COLORREF color )
{
    HWND tree = CreateWindowA( WC_TREEVIEWA, "", WS_CHILD | WS_VISIBLE | style, 0, 0, 300, 200, parent, 0, 0, 0 );
    COLORREF want = color == CLR_NONE ? GetSysColor( COLOR_WINDOW ) : color;
    TVINSERTSTRUCTA insert = { .hInsertAfter = TVI_LAST };
    HTREEITEM item;
    RECT rect;
    HDC dc;

    if (explorer) set_theme( tree, L"Explorer", NULL );
    if (color != CLR_NONE) SendMessageA( tree, TVM_SETBKCOLOR, 0, color );
    insert.item.mask = TVIF_TEXT | TVIF_CHILDREN;
    insert.item.cChildren = 1;
    insert.item.pszText = (char *)"Selected";
    item = (HTREEITEM)SendMessageA( tree, TVM_INSERTITEMA, 0, (LPARAM)&insert );
    SendMessageA( tree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)item );
    insert.item.pszText = (char *)"Plastic";
    item = (HTREEITEM)SendMessageA( tree, TVM_INSERTITEMA, 0, (LPARAM)&insert );
    RedrawWindow( tree, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW );
    memcpy( &rect, &item, sizeof(item) );  /* TVM_GETITEMRECT takes the item from the rectangle */
    SendMessageA( tree, TVM_GETITEMRECT, TRUE, (LPARAM)&rect );

    dc = GetDC( tree );
    check( name, "behind the text", dc, rect.left + 1, rect.top + 1, want );
    check( name, "beside the text", dc, 280, rect.top + 1, want );
    check( name, "below the items", dc, 280, 180, want );
    ReleaseDC( tree, dc );
    DestroyWindow( tree );
}

int main(void)
{
    const DWORD buttons = TVS_HASBUTTONS | TVS_LINESATROOT, solidworks = buttons | TVS_SHOWSELALWAYS | TVS_TRACKSELECT;
    const COLORREF gray = RGB( 215, 218, 222 );
    BOOL (WINAPI *init)( const INITCOMMONCONTROLSEX * );
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_TREEVIEW_CLASSES };
    ACTCTXA ctx = { sizeof(ctx) };
    ULONG_PTR cookie;
    char path[MAX_PATH];
    HANDLE file, context;
    DWORD written;
    HWND parent;

    GetTempPathA( sizeof(path) - 32, path );
    strcat( path, "test_tree_background.manifest" );
    file = CreateFileA( path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL );
    WriteFile( file, manifest, sizeof(manifest) - 1, &written, NULL );
    CloseHandle( file );
    ctx.lpSource = path;
    context = CreateActCtxA( &ctx );
    DeleteFileA( path );
    if (context == INVALID_HANDLE_VALUE || !ActivateActCtx( context, &cookie )) return printf( "FAIL no comctl32 version 6\n" ), 1;
    init = (void *)GetProcAddress( LoadLibraryA( "comctl32.dll" ), "InitCommonControlsEx" );
    set_theme = (void *)GetProcAddress( LoadLibraryA( "uxtheme.dll" ), "SetWindowTheme" );
    init( &icc );

    parent = CreateWindowExA( WS_EX_TOPMOST, "Static", "tree background", WS_POPUP | WS_VISIBLE, 60, 60, 300, 200, 0, 0, 0, 0 );
    test_tree( parent, "SOLIDWORKS' style, gray", solidworks, TRUE, gray );
    test_tree( parent, "SOLIDWORKS' style, default", solidworks, TRUE, CLR_NONE );
    test_tree( parent, "lines, gray", buttons | TVS_HASLINES, TRUE, gray );
    test_tree( parent, "full row, gray", buttons | TVS_FULLROWSELECT, TRUE, gray );
    test_tree( parent, "no buttons, gray", 0, TRUE, gray );
    test_tree( parent, "no Explorer theme, gray", buttons, FALSE, gray );
    test_tree( parent, "no Explorer theme, default", buttons, FALSE, CLR_NONE );
    DestroyWindow( parent );
    printf( "%d failures\n", failures );
    return failures != 0;
}
