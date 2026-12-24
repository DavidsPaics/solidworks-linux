/* Paths with forward slashes in the file name field of Open and Save dialogs. In Wine also paths of the Unix
 * system, as a file manager on Linux copies them. The dialogs appear on a desktop of their own that is never shown.
 *
 * x86_64-w64-mingw32-gcc -O2 -municode -o test_dialog_slashes.exe test_dialog_slashes.c -lcomdlg32 -lole32 -luuid
 */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <commdlg.h>
#include <shobjidl.h>
#include <stdio.h>
#include <wchar.h>

static const WCHAR title[] = L"swl file dialog";
static HDESK desk;
static int failed;
static BOOL refused;
static volatile BOOL done;

static BOOL CALLBACK find_window(HWND hwnd, LPARAM lparam)
{
    WCHAR name[40], text[100];

    GetClassNameW(hwnd, name, 40);
    if (wcscmp(name, L"#32770") || !IsWindowVisible(hwnd)) return TRUE;
    GetWindowTextW(hwnd, text, 100);
    if (wcscmp(text, title))  /* a message box: the name was refused */
    {
        refused = TRUE;
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
    else if (refused) PostMessageW(hwnd, WM_COMMAND, IDCANCEL, 0);
    else if (!lparam) PostMessageW(hwnd, WM_COMMAND, IDOK, 0);
    return FALSE;
}

/* presses Open once, closes a message box and cancels the dialog after that */
static DWORD WINAPI press(void *arg)
{
    int i;

    SetThreadDesktop(desk);
    for (i = 0; !done; i++)
    {
        Sleep(500);
        if (i == 6) refused = TRUE;
        if (!done) EnumDesktopWindows(desk, find_window, i % 3);
    }
    return 0;
}

static void check(const char *what, const WCHAR *name, const WCHAR *folder, const WCHAR *expected, int kind)
{
    WCHAR result[MAX_PATH];
    HANDLE thread;

    refused = done = FALSE;
    result[0] = 0;
    thread = CreateThread(NULL, 0, press, NULL, 0, NULL);
    if (kind < 2)
    {
        OPENFILENAMEW ofn = {sizeof(ofn)};

        wcscpy(result, name);
        ofn.lpstrFile = result;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrTitle = title;
        ofn.lpstrInitialDir = folder;
        ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (kind ? !GetSaveFileNameW(&ofn) : !GetOpenFileNameW(&ofn)) result[0] = 0;
    }
    else
    {
        IFileOpenDialog *dialog;
        IShellItem *item;
        WCHAR *path;

        CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&dialog);
        if (SUCCEEDED(SHCreateItemFromParsingName(folder, NULL, &IID_IShellItem, (void **)&item)))
        {
            IFileOpenDialog_SetFolder(dialog, item);
            IShellItem_Release(item);
        }
        IFileOpenDialog_SetTitle(dialog, title);
        IFileOpenDialog_SetFileName(dialog, name);
        if (IFileOpenDialog_Show(dialog, NULL) == S_OK && SUCCEEDED(IFileOpenDialog_GetResult(dialog, &item)))
        {
            if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path)))
            {
                wcscpy(result, path);
                CoTaskMemFree(path);
            }
            IShellItem_Release(item);
        }
        IFileOpenDialog_Release(dialog);
    }
    done = TRUE;
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    if (_wcsicmp(result, expected)) failed = 1;
    printf("%s %s, %s%s\n", _wcsicmp(result, expected) ? "NOT OK" : "ok    ",
           kind == 0 ? "Open" : kind == 1 ? "Save" : "IFileOpenDialog", what, result[0] ? "" : ": refused");
}

static DWORD WINAPI run(void *arg)
{
    WCHAR temp[MAX_PATH], folder[MAX_PATH], file[MAX_PATH], name[MAX_PATH], *p;
    char *(CDECL *get_unix_name)(const WCHAR *);
    HANDLE handle;
    int kind;

    SetThreadDesktop(desk);
    CoInitialize(NULL);
    GetTempPathW(MAX_PATH, temp);
    GetLongPathNameW(temp, temp, MAX_PATH);
    swprintf(folder, MAX_PATH, L"%lsswl slashes", temp);
    CreateDirectoryW(folder, NULL);
    swprintf(file, MAX_PATH, L"%ls\\a file.txt", folder);
    handle = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    CloseHandle(handle);
    get_unix_name = (void *)GetProcAddress(GetModuleHandleW(L"kernel32"), "wine_get_unix_file_name");

    for (kind = 0; kind < 3; kind++)
    {
        if (kind == 1) DeleteFileW(file);
        if (kind == 2) CloseHandle(CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));
        check("full path with backslashes", file, temp, file, kind);
        wcscpy(name, file);
        for (p = name; *p; p++) if (*p == '\\') *p = '/';
        check("full path with forward slashes", name, temp, file, kind);
        check("folder and name with a forward slash", L"swl slashes/a file.txt", temp, file, kind);
        if (get_unix_name)
        {
            char *unix_folder = get_unix_name(folder);
            WCHAR path[MAX_PATH];

            MultiByteToWideChar(CP_UTF8, 0, unix_folder, -1, path, MAX_PATH);
            wcscat(path, L"/a file.txt");
            check("Unix path", path, temp, file, kind);
        }
    }
    DeleteFileW(file);
    RemoveDirectoryW(folder);
    CoUninitialize();
    return 0;
}

int main(void)
{
    HANDLE thread;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (!(desk = CreateDesktopW(L"swl file dialogs", NULL, NULL, 0, GENERIC_ALL, NULL)))
    {
        printf("NOT OK no desktop: %lu\n", GetLastError());
        return 1;
    }
    thread = CreateThread(NULL, 0, run, NULL, 0, NULL);
    if (WaitForSingleObject(thread, 100000)) { printf("NOT OK it hangs\n"); return 1; }
    return failed;
}
