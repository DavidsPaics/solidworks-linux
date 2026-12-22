/*
 * overwrite.exe: Enter answers No to "File already exists. Do you want to replace it?".
 *
 * On Windows, Enter keeps the existing file. Wine preselected Yes, so pressing Enter twice in Save As
 * replaced it. Presses Enter there in IFileSaveDialog and GetSaveFileName, with a temporary file.
 * Exit 0 = passed.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o overwrite.exe overwrite.c -lole32 -luuid -luser32 -lcomdlg32
 */
#define COBJMACROS
#include <windows.h>
#include <commdlg.h>
#include <shobjidl.h>
#include <stdio.h>

static int failures, asked;
static const char *dialog_name;
static void check(int ok, const char *what) { printf("%s: %s: %s\n", ok ? "ok" : "FAIL", dialog_name, what); if (!ok) failures++; }

static BOOL CALLBACK find_dialogs(HWND hwnd, LPARAM lp)
{
    HWND *found = (HWND *)lp;
    WCHAR cls[16] = {0};

    GetClassNameW(hwnd, cls, 16);
    if (!IsWindowVisible(hwnd) || lstrcmpW(cls, L"#32770")) return TRUE;
    if (GetDlgItem(hwnd, IDYES) && GetDlgItem(hwnd, IDNO)) found[1] = hwnd;
    else found[0] = hwnd;
    return TRUE;
}

static void CALLBACK timer(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    static int ticks;
    HWND found[2] = {0};

    EnumThreadWindows(GetCurrentThreadId(), find_dialogs, (LPARAM)found);
    if (found[1])
    {
        asked++;
        PostMessageW(GetFocus(), WM_KEYDOWN, VK_RETURN, 0x001c0001);
    }
    else if (found[0] && !asked && ticks++ < 10)
        PostMessageW(found[0], WM_COMMAND, IDOK, 0);
    else if (found[0])
    {
        ticks = 0;
        PostMessageW(found[0], WM_COMMAND, IDCANCEL, 0);
    }
}

int main(void)
{
    WCHAR dir[MAX_PATH], path[MAX_PATH];
    OPENFILENAMEW ofn = {sizeof(ofn)};
    IFileSaveDialog *dialog;
    UINT_PTR id;

    CoInitialize(NULL);
    GetTempPathW(MAX_PATH, dir);
    GetTempFileNameW(dir, L"ovr", 0, path);
    id = SetTimer(NULL, 0, 700, timer);

    dialog_name = "IFileSaveDialog";
    if (SUCCEEDED(CoCreateInstance(&CLSID_FileSaveDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileSaveDialog, (void **)&dialog)))
    {
        IFileSaveDialog_SetFileName(dialog, path);
        check(IFileSaveDialog_Show(dialog, NULL) != S_OK, "Enter does not replace the file");
        IFileSaveDialog_Release(dialog);
    }
    check(asked == 1, "it asked before replacing the file");

    asked = 0;
    dialog_name = "GetSaveFileName";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_EXPLORER;
    check(!GetSaveFileNameW(&ofn), "Enter does not replace the file");
    check(asked == 1, "it asked before replacing the file");

    KillTimer(NULL, id);
    DeleteFileW(path);
    printf("%s\n", failures ? "FAIL" : "all checks passed");
    return !!failures;
}
