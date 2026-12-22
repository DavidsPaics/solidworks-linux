/*
 * savebar.exe: a Save dialog makes room for an application's own controls at the bottom.
 *
 * SOLIDWORKS' Save As adds options ("Save as copy and continue", prefix, suffix, Advanced) below the
 * file name. It positions them relative to an empty-titled ToolbarWindow32 it finds with
 * FindWindowExW(dialog, NULL, L"ToolbarWindow32", L"") (the "Hide Folders" toggle on Windows), and
 * makes the DUIViewWndClassName window smaller to get the space. On Windows the file name and type are
 * inside that window, so they move up with it. This resizes the window the same way and checks that the
 * file name row follows, and that the file list never extends behind the row.
 * Shows an IFileSaveDialog for a moment and cancels it. Exit 0 = passed.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o savebar.exe savebar.c -lole32 -luuid -luser32
 */
#define COBJMACROS
#include <windows.h>
#include <shobjidl.h>
#include <stdio.h>

static int failures;
static HWND anchor, filetype, savebtn, host, list;
static void check(int ok, const char *what) { printf("%s: %s\n", ok ? "ok" : "FAIL", what); if (!ok) failures++; }
static int bottom(HWND h) { RECT r; GetWindowRect(h, &r); return r.bottom; }
static int top(HWND h) { RECT r; GetWindowRect(h, &r); return r.top; }

static BOOL CALLBACK find(HWND hwnd, LPARAM lp)
{
    WCHAR cls[64], txt[8] = {0};
    GetClassNameW(hwnd, cls, 64);
    GetWindowTextW(hwnd, txt, 8);
    if (!anchor && !lstrcmpiW(cls, L"ToolbarWindow32") && !txt[0]) anchor = hwnd; /* empty-titled */
    if (!filetype && GetDlgCtrlID(hwnd) == 0x470) filetype = hwnd;
    if (!host && !lstrcmpiW(cls, L"DUIViewWndClassName")) host = hwnd;
    if (!list && !lstrcmpiW(cls, L"SHELLDLL_DefView")) list = hwnd;
    return TRUE;
}

static void check_rows(const char *when)
{
    int gap = top(savebtn) - bottom(filetype);
    printf("   %s: file list ends at %d, file type row %d-%d, Save button at %d (gap %d)\n", when,
           bottom(list), top(filetype), bottom(filetype), top(savebtn), gap);
    check(bottom(list) <= top(filetype), "the file list ends above the file name row");
    check(bottom(filetype) <= bottom(host), "the file name row is inside DUIViewWndClassName");
}

static void resize_host(int by)
{
    RECT r;
    GetClientRect(host, &r);
    SetWindowPos(host, NULL, 0, 0, r.right, r.bottom + by, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void CALLBACK timer(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    HWND dialog = GetActiveWindow();
    WCHAR cls[16] = {0};
    int type_top, list_bottom;
    RECT r;

    KillTimer(NULL, id);
    if (dialog) GetClassNameW(dialog, cls, 16);
    if (lstrcmpW(cls, L"#32770")) { check(0, "found the Save dialog"); ExitProcess(1); }
    EnumChildWindows(dialog, find, 0);
    savebtn = GetDlgItem(dialog, IDOK);
    check(anchor != NULL, "the Save dialog has an empty-titled ToolbarWindow32 to anchor on");
    check(host && list && filetype && savebtn, "found the file list, its host, the file type row and Save button");
    if (host && list && filetype && savebtn)
    {
        check_rows("initially");
        type_top = top(filetype);
        list_bottom = bottom(list);

        resize_host(-54);
        check_rows("host 54 px shorter");
        check(top(filetype) == type_top - 54, "the file name row moved up with the host");
        check(bottom(list) == list_bottom - 54, "the file list became shorter with the host");

        resize_host(54);
        check_rows("host restored");
        check(top(filetype) == type_top, "the file name row moved back");

        resize_host(-54);
        GetWindowRect(dialog, &r);
        SetWindowPos(dialog, NULL, 0, 0, r.right - r.left + 40, r.bottom - r.top + 60, SWP_NOMOVE | SWP_NOZORDER);
        check_rows("dialog 60 px taller");
        check(top(filetype) == type_top + 60, "resizing the dialog lays it out again");
    }
    PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
}

int main(void)
{
    IFileSaveDialog *d;
    CoInitialize(NULL);
    if (FAILED(CoCreateInstance(&CLSID_FileSaveDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileSaveDialog, (void **)&d)))
        { check(0, "create IFileSaveDialog"); printf("FAIL\n"); return 1; }
    IFileSaveDialog_SetFileName(d, L"part.SLDPRT");
    SetTimer(NULL, 0, 1200, timer);
    IFileSaveDialog_Show(d, NULL);
    IFileSaveDialog_Release(d);
    printf("%s\n", failures ? "FAIL" : "all checks passed");
    return !!failures;
}
