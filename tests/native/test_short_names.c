/* Short (8.3) file names: a file and its neighbour with another extension must share the base name, as on
 * Windows. ATL's registrar opens the type library of SWMARK~1.DLL as SWMARK~1.TLB; the 3DEXPERIENCE
 * Marketplace add-in registers itself that way.
 *
 * x86_64-w64-mingw32-gcc -O2 -municode -o test_short_names.exe test_short_names.c
 */
#include <windows.h>
#include <stdio.h>

static int failed;

static void ok(int cond, const char *what)
{
    printf("%s %s\n", cond ? "ok    " : "NOT OK", what);
    if (!cond) failed = 1;
}

static void create(const WCHAR *path)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD n;
    if (h == INVALID_HANDLE_VALUE) { printf("NOT OK create %ls: %lu\n", path, GetLastError()); exit(1); }
    WriteFile(h, wcsrchr(path, '.'), 8, &n, NULL);
    CloseHandle(h);
}

/* the first two bytes identify the file: create() writes its extension */
static BOOL is_file(const WCHAR *path, const WCHAR *ext)
{
    WCHAR data[5] = {0};
    DWORD n = 0;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    ReadFile(h, data, 8, &n, NULL);
    CloseHandle(h);
    return !wcsncmp(data, ext, 4);
}

int wmain(void)
{
    static const WCHAR *names[] = { L"Marketplace Addin.dll", L"Marketplace Addin.tlb",
                                    L"Marketplace Addin.html", L"Marketplace Addin.htm" };
    WCHAR dir[MAX_PATH], path[4][MAX_PATH], sh[4][MAX_PATH], swapped[MAX_PATH];
    int i, j;

    GetTempPathW(MAX_PATH, dir);
    wcscat(dir, L"swl short names");
    CreateDirectoryW(dir, NULL);
    for (i = 0; i < 4; i++)
    {
        swprintf(path[i], MAX_PATH, L"%ls\\%ls", dir, names[i]);
        create(path[i]);
    }
    for (i = 0; i < 4; i++)
    {
        GetShortPathNameW(path[i], sh[i], MAX_PATH);
        printf("       %ls = %ls\n", names[i], wcsrchr(sh[i], '\\') + 1);
    }

    ok(is_file(sh[0], L".dll"), "the short name opens the file");
    wcscpy(swapped, sh[0]);
    wcscpy(wcsrchr(swapped, '.'), L".tlb");
    ok(is_file(swapped, L".tlb"), "its short name with another extension opens the neighbour");
    ok(is_file(sh[2], L".htm") && is_file(sh[3], L".htm"), "names with a long and a short extension open");
    for (i = 0; i < 4; i++) for (j = 0; j < i; j++)
        if (!wcsicmp(sh[i], sh[j])) { printf("NOT OK %ls and %ls share a short name\n", names[i], names[j]); failed = 1; }

    /* the name that Wine 11.23 made from the whole file name: registries still hold such names */
    swprintf(swapped, MAX_PATH, L"%ls\\MARK~L4I.DLL", dir);
    if (GetModuleHandleW(L"ntdll") && GetProcAddress(GetModuleHandleW(L"ntdll"), "wine_get_version"))
    {
        WCHAR found[MAX_PATH] = L"";
        ok(is_file(swapped, L".dll"), "the short name from before this change still opens the file");
        ok(GetLongPathNameW(swapped, found, MAX_PATH) && !wcscmp(wcsrchr(found, '\\') + 1, names[0]),
           "and has the right long name");
        swprintf(swapped, MAX_PATH, L"%ls\\MARK~XYZ.DLL", dir);
        ok(!GetLongPathNameW(swapped, found, MAX_PATH), "a short name that belongs to no file is not found");
    }
    for (i = 0; i < 4; i++)
    {
        WCHAR found[MAX_PATH] = L"";
        ok(GetLongPathNameW(sh[i], found, MAX_PATH) && !wcscmp(wcsrchr(found, '\\') + 1, names[i]),
           "the short name has the right long name");
    }

    for (i = 0; i < 4; i++) DeleteFileW(path[i]);
    RemoveDirectoryW(dir);
    return failed;
}
