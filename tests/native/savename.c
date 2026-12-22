/*
 * savename.exe: the suggested file name in a Save dialog (IFileSaveDialog).
 *
 * SOLIDWORKS' Save As sets the file name, and its handler for the first OnFolderChange event empties
 * the file name box. On Windows the dialog isn't fully set up at that point, so the name still shows
 * (selected); in Wine the box stayed empty and the name had to be typed again.
 * In its Open dialog the handler writes "*.*" there, which stayed in front of what the user typed.
 * This shows both dialogs with a handler that does the same, reads the box and cancels. Exit 0 = passed.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o savename.exe savename.c -lole32 -luuid -luser32
 */
#define COBJMACROS
#include <windows.h>
#include <shobjidl.h>
#include <stdio.h>

static HWND edit, dialog;
static const WCHAR *text; /* written to the box by the event handler */
static int changes, cleared, failures;
static WCHAR shown[260];
static DWORD sel_start, sel_end;

static BOOL CALLBACK find_edit(HWND hwnd, LPARAM lp)
{
    WCHAR cls[32];
    GetClassNameW(hwnd, cls, 32);
    if (!lstrcmpiW(cls, L"Edit") && (GetDlgCtrlID(hwnd) == 1152 || GetDlgCtrlID(hwnd) == 1001)) { edit = hwnd; return FALSE; }
    return TRUE;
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
    if (changes++ || FAILED(IFileDialog_QueryInterface(d, &IID_IOleWindow, (void **)&w))) return S_OK;
    if (SUCCEEDED(IOleWindow_GetWindow(w, &dialog)) && dialog)
    {
        EnumChildWindows(dialog, find_edit, 0);
        if (edit) { SetWindowTextW(edit, text); cleared = 1; }
    }
    IOleWindow_Release(w);
    return S_OK;
}
static HRESULT WINAPI share(IFileDialogEvents *i, IFileDialog *d, IShellItem *s, FDE_SHAREVIOLATION_RESPONSE *r) { return E_NOTIMPL; }
static HRESULT WINAPI over(IFileDialogEvents *i, IFileDialog *d, IShellItem *s, FDE_OVERWRITE_RESPONSE *r) { return E_NOTIMPL; }
static IFileDialogEventsVtbl vtbl = {qi, ref, ref, ok_, changing, change, ok_, share, ok_, over};
static IFileDialogEvents events = {&vtbl};

static void CALLBACK timer(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    KillTimer(NULL, id);
    if (!dialog) dialog = GetActiveWindow();
    if (!edit) EnumChildWindows(dialog, find_edit, 0);
    if (edit) { GetWindowTextW(edit, shown, 260); SendMessageW(edit, EM_GETSEL, (WPARAM)&sel_start, (LPARAM)&sel_end); }
    PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
}

static void check(int ok, const char *what) { printf("%s: %s\n", ok ? "ok" : "FAIL", what); if (!ok) failures++; }

static void test(REFCLSID clsid, const WCHAR *name, const WCHAR *written)
{
    const WCHAR *expect = name ? name : L"";
    IFileDialog *d;
    DWORD cookie;

    edit = dialog = NULL;
    changes = cleared = 0;
    shown[0] = 0;
    sel_start = sel_end = 0;
    text = written;
    if (FAILED(CoCreateInstance(clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&d))) { check(0, "create"); return; }
    if (name) IFileDialog_SetFileName(d, name);
    IFileDialog_Advise(d, &events, &cookie);
    SetTimer(NULL, 0, 1200, timer);
    IFileDialog_Show(d, NULL);
    printf("   folder changes %d, handler wrote '%ls': %s, box shows '%ls', selection %lu-%lu\n", changes, written,
           cleared ? "yes" : "no (box not found)", shown, sel_start, sel_end);
    check(!lstrcmpW(shown, expect), name ? "the suggested name shows" : "the box is empty");
    if (name) check(!sel_start && sel_end > 0, "it is selected, so typing replaces it");
    IFileDialog_Release(d);
}

int main(void)
{
    CoInitialize(NULL);
    test(&CLSID_FileSaveDialog, L"plate.SLDPRT", L"");
    test(&CLSID_FileOpenDialog, NULL, L"*.*");
    printf("%s\n", failures ? "FAIL" : "all checks passed");
    return !!failures;
}
