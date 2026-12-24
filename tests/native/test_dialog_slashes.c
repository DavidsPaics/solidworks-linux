/* Paths typed into the file name field of Open and Save dialogs.
 *
 * Wine also accepts forward slashes and paths of the Unix system, as a file manager on Linux copies them. Windows
 * refuses both, so the test expects that there. The dialogs appear on a desktop of their own that is never shown.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_dialog_slashes.exe test_dialog_slashes.c -lcomdlg32 -lole32 -luuid -lshell32
 */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <commdlg.h>
#include <shobjidl.h>
#include <stdio.h>
#include <wchar.h>

static HDESK desk;
static int failed;
static const WCHAR *typed;
static HWND dialog, field, message;
static volatile BOOL done;

/* the file name field: 1148 in most dialogs, 1001 in the Save dialog of Windows */
static BOOL CALLBACK find_field(HWND hwnd, LPARAM lparam)
{
    WCHAR name[40];
    int id = GetDlgCtrlID(hwnd);

    GetClassNameW(hwnd, name, 40);
    if (wcsicmp(name, L"Edit") || (id != 1148 && id != 1001 && id != 1152) || !IsWindowVisible(hwnd)) return TRUE;
    field = hwnd;
    return FALSE;
}

static BOOL CALLBACK find_window(HWND hwnd, LPARAM lparam)
{
    WCHAR name[40];

    GetClassNameW(hwnd, name, 40);
    if (wcscmp(name, L"#32770") || !IsWindowVisible(hwnd)) return TRUE;
    field = NULL;
    EnumChildWindows(hwnd, find_field, 0);
    if (field) dialog = hwnd;
    else message = hwnd;
    return TRUE;
}

/* types the name, presses the button, and cancels the dialog if the name was refused */
static DWORD WINAPI type_name(void *arg)
{
    BOOL pressed = FALSE;
    int wait = 0;

    SetThreadDesktop(desk);
    while (!done)
    {
        HWND edit;

        Sleep(250);
        dialog = message = field = NULL;
        EnumDesktopWindows(desk, find_window, 0);
        if (message)
        {
            PostMessageW(message, WM_CLOSE, 0, 0);
            wait = 100;
        }
        else if (dialog && !pressed)
        {
            field = NULL;
            EnumChildWindows(dialog, find_field, 0);
            if (!(edit = field)) continue;
            Sleep(500);
            SendMessageW(edit, WM_SETTEXT, 0, (LPARAM)typed);
            PostMessageW(dialog, WM_COMMAND, IDOK, (LPARAM)GetDlgItem(dialog, IDOK));
            pressed = TRUE;
        }
        else if (dialog && pressed && ++wait > 16) PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
    }
    return 0;
}

static void check(const char *what, const WCHAR *name, const WCHAR *folder, const WCHAR *expected, int kind)
{
    static const char *kinds[] = {"Open", "Save", "IFileOpenDialog"};
    WCHAR result[MAX_PATH];
    HANDLE thread;
    BOOL good;

    done = FALSE;
    typed = name;
    result[0] = 0;
    thread = CreateThread(NULL, 0, type_name, NULL, 0, NULL);
    if (kind < 2)
    {
        OPENFILENAMEW ofn = {sizeof(ofn)};

        ofn.lpstrFile = result;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrInitialDir = folder;
        ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (kind ? !GetSaveFileNameW(&ofn) : !GetOpenFileNameW(&ofn)) result[0] = 0;
    }
    else
    {
        IFileOpenDialog *open;
        IShellItem *item;
        WCHAR *path;

        CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&open);
        if (SUCCEEDED(SHCreateItemFromParsingName(folder, NULL, &IID_IShellItem, (void **)&item)))
        {
            IFileOpenDialog_SetFolder(open, item);
            IShellItem_Release(item);
        }
        if (IFileOpenDialog_Show(open, NULL) == S_OK && SUCCEEDED(IFileOpenDialog_GetResult(open, &item)))
        {
            if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path)))
            {
                wcscpy(result, path);
                CoTaskMemFree(path);
            }
            IShellItem_Release(item);
        }
        IFileOpenDialog_Release(open);
    }
    done = TRUE;
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    good = !_wcsicmp(result, expected);
    if (!good) failed = 1;
    printf("%s %s, %s: %s\n", good ? "ok    " : "NOT OK", kinds[kind], what, result[0] ? "accepted" : "refused");
}

static DWORD WINAPI run(void *arg)
{
    WCHAR home[MAX_PATH], folder[MAX_PATH], file[MAX_PATH], name[MAX_PATH], *p;
    char *(CDECL *get_unix_name)(const WCHAR *);
    const WCHAR *slashes;
    int kind;

    SetThreadDesktop(desk);
    CoInitialize(NULL);
    /* not in the temp folder, which Windows treats specially */
    GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    swprintf(folder, MAX_PATH, L"%ls\\swl slashes", home);
    CreateDirectoryW(folder, NULL);
    swprintf(file, MAX_PATH, L"%ls\\a file.txt", folder);
    get_unix_name = (void *)GetProcAddress(GetModuleHandleW(L"kernel32"), "wine_get_unix_file_name");
    slashes = get_unix_name ? file : L"";

    for (kind = 0; kind < 3; kind++)
    {
        if (kind == 1) DeleteFileW(file);
        else CloseHandle(CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));
        check("full path with backslashes", file, home, file, kind);
        wcscpy(name, file);
        for (p = name; *p; p++) if (*p == '\\') *p = '/';
        check("full path with forward slashes", name, home, slashes, kind);
        check("folder and name with a forward slash", L"swl slashes/a file.txt", home, slashes, kind);
        if (get_unix_name)
        {
            WCHAR path[MAX_PATH];

            MultiByteToWideChar(CP_UTF8, 0, get_unix_name(folder), -1, path, MAX_PATH);
            wcscat(path, L"/a file.txt");
            check("Unix path", path, home, file, kind);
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
    if (WaitForSingleObject(thread, 170000)) { printf("NOT OK it hangs\n"); return 1; }
    return failed;
}
