/*
 * savename.exe: the suggested file name in a Save dialog (IFileSaveDialog).
 *
 * SOLIDWORKS' Save As sets the file name, and its handler for the first OnFolderChange event empties
 * the file name box. On Windows the dialog isn't fully set up at that point, so the name still shows
 * (selected); in Wine the box stayed empty and the name had to be typed again.
 * This shows a Save dialog whose handler does the same, reads the box and cancels. Exit 0 = passed.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o savename.exe savename.c -lole32 -luuid -luser32
 */
#define COBJMACROS
#include <windows.h>
#include <shobjidl.h>
#include <stdio.h>

static HWND edit, dialog;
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
        if (edit) { SetWindowTextW(edit, L""); cleared = 1; }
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

int main(void)
{
    IFileSaveDialog *d;
    WCHAR *name = NULL;
    DWORD cookie;

    CoInitialize(NULL);
    if (FAILED(CoCreateInstance(&CLSID_FileSaveDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileSaveDialog, (void **)&d))) return 1;
    IFileSaveDialog_SetFileName(d, L"plate.SLDPRT");
    IFileSaveDialog_Advise(d, &events, &cookie);
    SetTimer(NULL, 0, 1200, timer);
    IFileSaveDialog_Show(d, NULL);
    IFileSaveDialog_GetFileName(d, &name);
    printf("   folder changes %d, box emptied in the first: %s, box shows '%ls', selection %lu-%lu\n", changes,
           cleared ? "yes" : "no (not found)", shown, sel_start, sel_end);
    check(!lstrcmpW(shown, L"plate.SLDPRT"), "the suggested name shows");
    check(!sel_start && sel_end > 0, "it is selected, so typing replaces it");
    IFileSaveDialog_Release(d);
    printf("%s\n", failures ? "FAIL" : "all checks passed");
    return !!failures;
}
