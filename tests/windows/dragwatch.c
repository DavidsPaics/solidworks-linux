/* dragwatch.exe: what does a drag offer, and what does a target answer?
 *   Left half of the window: drop target. Drag something over it; it logs the names, media and sizes of all formats, and the allowed effects. It never logs contents or folder names.
 *   Right half: drag source. Press the button there and drag to another program; it offers CF_HDROP with the file given
 *   on the command line and logs every effect that the target under the cursor answers.
 * Log: dragwatch.log beside the program.   x86_64-w64-mingw32-gcc -municode -o dragwatch.exe dragwatch.c -lole32 -luuid -lgdi32 -lshell32 -mwindows */
#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <shlobj.h>
#include <stdio.h>
static FILE *out; static WCHAR file[MAX_PATH]; static DWORD last = 0xdead;
static void say( const char *f, ... ) { va_list a; va_start( a, f ); vfprintf( out, f, a ); va_end( a ); fflush( out ); }
static const char *fmtname( CLIPFORMAT c ) { static char b[200]; if (!GetClipboardFormatNameA( c, b, 200 )) sprintf( b, "#%u", c ); return b; }
/* Names, media and sizes only: no contents, and of a CF_HDROP only the file name without its folder. */
static void ask( IDataObject *o, const char *name, CLIPFORMAT format ) {
    static const struct { DWORD tymed; const char *name; } media[] = { { TYMED_HGLOBAL, "HGLOBAL" }, { TYMED_FILE, "FILE" },
        { TYMED_ISTREAM, "ISTREAM" }, { TYMED_ISTORAGE, "ISTORAGE" }, { TYMED_GDI, "GDI" }, { TYMED_MFPICT, "MFPICT" }, { TYMED_ENHMF, "ENHMF" } };
    int i; say( "    %-26s", name );
    for (i = 0; i < (int)(sizeof(media)/sizeof(*media)); i++) { FORMATETC q = { format, NULL, DVASPECT_CONTENT, -1, media[i].tymed }; HRESULT hr = IDataObject_QueryGetData( o, &q );
        if (hr == S_OK) say( " %s: yes", media[i].name ); else if (!i) say( " HGLOBAL: %#lx", hr ); }
    say( "\n" ); }
static void dump( IDataObject *o ) {
    static const char *names[] = { "SolidWorksPalette", "DM Appearance Tree", "Hyperlink", "UniformResourceLocator", "UniformResourceLocatorW", "3DCC Supplier Model",
        "SolidWorks Dissection", "SolidWorksPrivate", "Shell IDList Array", "FileNameW", "Preferred DropEffect", "DragContext", "DragImageBits", "DropDescription" };
    IEnumFORMATETC *e; FORMATETC f; STGMEDIUM m; IUnknown *u; HRESULT hr; int i;
    hr = IDataObject_EnumFormatEtc( o, DATADIR_GET, &e ); say( "  EnumFormatEtc (%#lx):\n", hr );
    if (!hr) { while (IEnumFORMATETC_Next( e, 1, &f, NULL ) == S_OK) {
        say( "    %-34s aspect %lu index %ld tymed %lx", f.cfFormat == CF_HDROP ? "CF_HDROP" : fmtname( f.cfFormat ), f.dwAspect, f.lindex, f.tymed );
        hr = IDataObject_GetData( o, &f, &m ); if (hr) say( " GetData %#lx", hr );
        else { if (m.tymed == TYMED_HGLOBAL) say( " size %u", (unsigned)GlobalSize( m.hGlobal ) );
            if (f.cfFormat == CF_HDROP) { WCHAR w[MAX_PATH]; if (DragQueryFileW( m.hGlobal, 0, w, MAX_PATH )) say( " %u file(s), first: %ls", DragQueryFileW( m.hGlobal, -1, NULL, 0 ), wcsrchr( w, '\\' ) ? wcsrchr( w, '\\' ) + 1 : w ); }
            ReleaseStgMedium( &m ); }
        say( "\n" ); } IEnumFORMATETC_Release( e ); }
    say( "  QueryGetData:\n" ); ask( o, "CF_HDROP", CF_HDROP );
    for (i = 0; i < (int)(sizeof(names)/sizeof(*names)); i++) ask( o, names[i], RegisterClipboardFormatA( names[i] ) );
    if (!IDataObject_QueryInterface( o, &IID_IDataObjectAsyncCapability, (void **)&u )) { say( "    has IDataObjectAsyncCapability\n" ); IUnknown_Release( u ); }
}
/* target */
static HRESULT WINAPI t_qi( IDropTarget *i, REFIID r, void **p ) { if (IsEqualGUID( r, &IID_IUnknown ) || IsEqualGUID( r, &IID_IDropTarget )) { *p = i; return S_OK; } *p = NULL; return E_NOINTERFACE; }
static ULONG WINAPI t_ref( IDropTarget *i ) { return 2; }
static HRESULT WINAPI t_enter( IDropTarget *i, IDataObject *o, DWORD k, POINTL p, DWORD *e ) { say( "TARGET enter: keys %lx allowed effects %#lx\n", k, *e ); dump( o ); *e = DROPEFFECT_COPY; return S_OK; }
static HRESULT WINAPI t_over( IDropTarget *i, DWORD k, POINTL p, DWORD *e ) { *e = DROPEFFECT_COPY; return S_OK; }
static HRESULT WINAPI t_leave( IDropTarget *i ) { say( "TARGET leave\n" ); return S_OK; }
static HRESULT WINAPI t_drop( IDropTarget *i, IDataObject *o, DWORD k, POINTL p, DWORD *e ) { say( "TARGET drop\n" ); *e = DROPEFFECT_NONE; return S_OK; }
static IDropTargetVtbl tv = { t_qi, t_ref, t_ref, t_enter, t_over, t_leave, t_drop }; static IDropTarget target = { &tv };
/* source */
static HRESULT WINAPI s_qi( IDropSource *i, REFIID r, void **p ) { if (IsEqualGUID( r, &IID_IUnknown ) || IsEqualGUID( r, &IID_IDropSource )) { *p = i; return S_OK; } *p = NULL; return E_NOINTERFACE; }
static ULONG WINAPI s_ref( IDropSource *i ) { return 2; }
static HRESULT WINAPI s_query( IDropSource *i, BOOL esc, DWORD k ) { if (esc) return DRAGDROP_S_CANCEL; return (k & MK_LBUTTON) ? S_OK : DRAGDROP_S_DROP; }
static HRESULT WINAPI s_feed( IDropSource *i, DWORD e ) { POINT p; HWND w; WCHAR c[64] = {0}; if (e != last) { GetCursorPos( &p ); w = WindowFromPoint( p ); GetClassNameW( w, c, 64 ); say( "SOURCE target answers effect %#lx (window class %.40ls)\n", e, c ); last = e; } return DRAGDROP_S_USEDEFAULTCURSORS; }
static IDropSourceVtbl sv = { s_qi, s_ref, s_ref, s_query, s_feed }; static IDropSource source = { &sv };
static void drag( void ) {
    PIDLIST_ABSOLUTE pidl; IShellFolder *sf; PCUITEMID_CHILD c; IDataObject *o; DWORD e = 0; HRESULT hr;
    if ((hr = SHParseDisplayName( file, NULL, &pidl, 0, NULL ))) { say( "SOURCE no such file %#lx\n", hr ); return; }
    SHBindToParent( pidl, &IID_IShellFolder, (void **)&sf, &c ); hr = IShellFolder_GetUIObjectOf( sf, NULL, 1, &c, &IID_IDataObject, NULL, (void **)&o );
    if (!hr) { last = 0xdead; say( "SOURCE drag starts\n" ); hr = DoDragDrop( o, &source, 0x80000001, &e ); say( "SOURCE result %#lx effect %#lx\n", hr, e ); IDataObject_Release( o ); }
    IShellFolder_Release( sf ); CoTaskMemFree( pidl );
}
static LRESULT CALLBACK proc( HWND h, UINT m, WPARAM w, LPARAM l ) {
    if (m == WM_LBUTTONDOWN && (short)LOWORD(l) >= 200) { drag(); return 0; }
    if (m == WM_PAINT) { PAINTSTRUCT p; HDC d = BeginPaint( h, &p ); RECT r = { 8, 8, 192, 190 }; DrawTextW( d, L"TARGET\n\nDrag an appearance from the SOLIDWORKS pane over here", -1, &r, DT_WORDBREAK ); r.left = 208; r.right = 392; DrawTextW( d, L"SOURCE\n\nPress here and drag onto the SOLIDWORKS model", -1, &r, DT_WORDBREAK ); MoveToEx( d, 200, 0, NULL ); LineTo( d, 200, 300 ); EndPaint( h, &p ); return 0; }
    if (m == WM_DESTROY) { PostQuitMessage( 0 ); return 0; }
    return DefWindowProcW( h, m, w, l ); }
int WINAPI wWinMain( HINSTANCE i, HINSTANCE p, WCHAR *cmd, int show ) {
    WNDCLASSW c = { 0, proc, 0, 0, i, 0, LoadCursorW( 0, (WCHAR *)IDC_ARROW ), (HBRUSH)(COLOR_WINDOW + 1), 0, L"dragwatch" }; HWND h; MSG m; WCHAR log[MAX_PATH];
    if (__argc > 1) lstrcpynW( file, __wargv[1], MAX_PATH );
    GetModuleFileNameW( 0, log, MAX_PATH ); lstrcpyW( wcsrchr( log, '.' ), L".log" ); out = _wfopen( log, L"w" );
    OleInitialize( NULL ); RegisterClassW( &c );
    h = CreateWindowExW( WS_EX_TOPMOST, L"dragwatch", L"dragwatch", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 500, 500, 416, 240, 0, 0, i, 0 );
    say( "register target %#lx\n", RegisterDragDrop( h, &target ) );
    while (GetMessageW( &m, 0, 0, 0 )) { TranslateMessage( &m ); DispatchMessageW( &m ); } return 0; }
