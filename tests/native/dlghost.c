/*
 * dlghost.exe: two things SOLIDWORKS relies on that were compared with real Windows 11.
 *
 *  - An Open dialog (IFileOpenDialog) has its folder view inside a DirectUIHWND window inside a
 *    DUIViewWndClassName window. SOLIDWORKS shrinks both and puts its Quick Filter buttons and
 *    configuration panel below them; without these windows it doesn't place its controls at all.
 *    It does that in WM_SIZE, after subclassing the dialog in the first OnFolderChange event.
 *  - A comctl32 v6 tree view reports the background colour it uses. Wine returned -1, which
 *    SOLIDWORKS then painted as a black bar in its Material dialog.
 * Shows an Open dialog for a moment and cancels it. Exit 0 = passed.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o dlghost.exe dlghost.c -lole32 -luuid -luser32
 */
#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <stdio.h>

static int failures;
static HWND duiview, directui, defview;
static WNDPROC old_proc;
static int sizes;
static void check(int ok, const char *what) { printf("%s: %s\n", ok ? "ok" : "FAIL", what); if (!ok) failures++; }

static BOOL CALLBACK find(HWND hwnd, LPARAM lp)
{
    WCHAR cls[64];
    GetClassNameW(hwnd, cls, 64);
    if (!duiview && !lstrcmpiW(cls, L"DUIViewWndClassName")) duiview = hwnd;
    if (!directui && !lstrcmpiW(cls, L"DirectUIHWND")) directui = hwnd;
    if (!defview && !lstrcmpiW(cls, L"SHELLDLL_DefView")) defview = hwnd;
    return TRUE;
}

static BOOL CALLBACK dialog_cb(HWND hwnd, LPARAM lp)
{
    WCHAR cls[64];
    GetClassNameW(hwnd, cls, 64);
    if (lstrcmpW(cls, L"#32770") || !IsWindowVisible(hwnd)) return TRUE;
    *(HWND *)lp = hwnd;
    return FALSE;
}

static int height(HWND hwnd) { RECT r; GetWindowRect(hwnd, &r); return r.bottom - r.top; }

static void CALLBACK timer(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    HWND dialog = 0;
    RECT r, d;
    int before;

    KillTimer(NULL, id);
    EnumThreadWindows(GetCurrentThreadId(), dialog_cb, (LPARAM)&dialog);
    EnumChildWindows(dialog, find, 0);
    check(duiview && directui && defview, "the dialog has both host windows and a folder view");
    check(old_proc && sizes, "WM_SIZE arrives after the first OnFolderChange event");
    if (duiview && directui && defview)
    {
        check(GetParent(duiview) == dialog && IsChild(duiview, directui) && IsChild(directui, defview), "they are nested as on Windows");
        GetClientRect(dialog, &d);
        GetWindowRect(duiview, &r);
        check(r.right - r.left > d.right / 2 && height(duiview) > d.bottom / 2, "the host fills the upper part of the dialog");
        before = height(defview);
        MapWindowPoints(NULL, dialog, (POINT *)&r, 2);
        /* what SOLIDWORKS does */
        MoveWindow(duiview, r.left, r.top, r.right - r.left, r.bottom - r.top - 72, TRUE);
        MoveWindow(directui, 0, 0, r.right - r.left, r.bottom - r.top - 68, TRUE);
        printf("   folder view height %d, after shrinking the hosts %d\n", before, height(defview));
        check(height(defview) < before - 50, "the folder view follows");
    }
    PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
}

static LRESULT CALLBACK subclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_SIZE) sizes++;
    return CallWindowProcW(old_proc, hwnd, msg, wp, lp);
}

static HRESULT WINAPI qi(IFileDialogEvents *i, REFIID iid, void **out)
{
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IFileDialogEvents)) { *out = i; return S_OK; }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI ref(IFileDialogEvents *i) { return 2; }
static HRESULT WINAPI ok_(IFileDialogEvents *i, IFileDialog *d) { return S_OK; }
static HRESULT WINAPI changing(IFileDialogEvents *i, IFileDialog *d, IShellItem *s) { return S_OK; }
static HRESULT WINAPI change(IFileDialogEvents *i, IFileDialog *d)
{
    IOleWindow *w;
    HWND hwnd = 0;
    if (old_proc || FAILED(IFileDialog_QueryInterface(d, &IID_IOleWindow, (void **)&w))) return S_OK;
    IOleWindow_GetWindow(w, &hwnd);
    if (hwnd) old_proc = (WNDPROC)SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)subclass);
    IOleWindow_Release(w);
    return S_OK;
}
static HRESULT WINAPI share(IFileDialogEvents *i, IFileDialog *d, IShellItem *s, FDE_SHAREVIOLATION_RESPONSE *r) { return E_NOTIMPL; }
static HRESULT WINAPI over(IFileDialogEvents *i, IFileDialog *d, IShellItem *s, FDE_OVERWRITE_RESPONSE *r) { return E_NOTIMPL; }
static IFileDialogEventsVtbl vtbl = {qi, ref, ref, ok_, changing, change, ok_, share, ok_, over};
static IFileDialogEvents events = {&vtbl};

static void test_dialog(void)
{
    IFileDialog *d;
    DWORD cookie;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&d))) { check(0, "create"); return; }
    IFileDialog_Advise(d, &events, &cookie);
    SetTimer(NULL, 0, 1200, timer);
    IFileDialog_Show(d, NULL);
    IFileDialog_Release(d);
}

static void test_tree(void)
{
    static const char manifest[] = "<assembly xmlns='urn:schemas-microsoft-com:asm.v1' manifestVersion='1.0'><dependency><dependentAssembly>"
        "<assemblyIdentity type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' "
        "publicKeyToken='6595b64144ccf1df' language='*'/></dependentAssembly></dependency></assembly>";
    char path[MAX_PATH];
    ACTCTXA ctx = {sizeof(ctx)};
    ULONG_PTR cookie;
    HANDLE file, act;
    COLORREF c;
    DWORD n;
    HWND tree;

    GetTempPathA(MAX_PATH, path);
    strcat(path, "dlghost.manifest");
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, manifest, sizeof(manifest) - 1, &n, NULL);
    CloseHandle(file);
    ctx.lpSource = path;
    act = CreateActCtxA(&ctx);
    ActivateActCtx(act, &cookie);
    LoadLibraryA("comctl32.dll");
    tree = CreateWindowA(WC_TREEVIEWA, "", WS_POPUP, 0, 0, 100, 100, 0, 0, 0, NULL);
    c = SendMessageA(tree, TVM_GETBKCOLOR, 0, 0);
    printf("   tree view background %08lx, COLOR_WINDOW %08lx\n", c, GetSysColor(COLOR_WINDOW));
    check(tree && c == GetSysColor(COLOR_WINDOW), "a v6 tree view reports the window colour by default");
    SendMessageA(tree, TVM_SETBKCOLOR, 0, RGB(1, 2, 3));
    check(SendMessageA(tree, TVM_GETBKCOLOR, 0, 0) == RGB(1, 2, 3), "and a colour that was set");
    DestroyWindow(tree);
    DeactivateActCtx(0, cookie);
    ReleaseActCtx(act);
    DeleteFileA(path);
}

int main(void)
{
    CoInitialize(NULL);
    test_tree();
    test_dialog();
    printf("%s\n", failures ? "FAIL" : "all checks passed");
    return !!failures;
}
