/* Finding files by names in another case, by short names and through links, in a folder with many files.
 *
 * On Linux, Wine has to list the folder for this. Prints how long it takes for names that don't exist (patch 0128).
 * Works on Windows as well.
 *
 * x86_64-w64-mingw32-gcc -municode -O2 -o test_name_lookup.exe test_name_lookup.c
 */
#include <windows.h>
#include <winioctl.h>
#include <stdio.h>

#define FILES 5000

static WCHAR dir[MAX_PATH];
static int failures;

static const WCHAR *in_dir(const WCHAR *name)
{
    static WCHAR path[4][MAX_PATH];
    static int i;

    i = (i + 1) % 4;
    swprintf(path[i], MAX_PATH, L"%ls\\%ls", dir, name);
    return path[i];
}

static BOOL create(const WCHAR *name)
{
    HANDLE file = CreateFileW(in_dir(name), GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);

    if (file == INVALID_HANDLE_VALUE) return FALSE;
    CloseHandle(file);
    return TRUE;
}

static BOOL exists(const WCHAR *name)
{
    return GetFileAttributesW(in_dir(name)) != INVALID_FILE_ATTRIBUTES;
}

static void check(const char *what, BOOL ok)
{
    printf("%s %s\n", ok ? "ok    " : "NOT OK", what);
    if (!ok) failures++;
}

/* a junction, which needs no special rights */
static BOOL create_link(const WCHAR *name, const WCHAR *target)
{
    struct
    {
        DWORD tag;
        WORD size, reserved, name_offset, name_size, print_offset, print_size;
        WCHAR path[MAX_PATH * 2];
    } data = {IO_REPARSE_TAG_MOUNT_POINT};
    HANDLE link;
    DWORD done;
    BOOL ok;
    int len;

    if (!CreateDirectoryW(in_dir(name), NULL)) return FALSE;
    link = CreateFileW(in_dir(name), GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (link == INVALID_HANDLE_VALUE) return FALSE;
    len = swprintf(data.path, MAX_PATH, L"\\??\\%ls", in_dir(target));
    data.name_size = len * sizeof(WCHAR);
    data.print_offset = data.name_size + sizeof(WCHAR);
    data.size = 4 * sizeof(WORD) + data.name_size + 2 * sizeof(WCHAR);
    ok = DeviceIoControl(link, FSCTL_SET_REPARSE_POINT, &data, data.size + 8, NULL, 0, &done, NULL);
    CloseHandle(link);
    return ok;
}

int wmain(void)
{
    WCHAR name[MAX_PATH], short_name[MAX_PATH], *p;
    LARGE_INTEGER start, end, freq;
    HANDLE file;
    int i, found = 0;

    GetTempPathW(MAX_PATH - 40, dir);
    lstrcatW(dir, L"swl-name-lookup");
    if (!CreateDirectoryW(dir, NULL)) return printf("NOT OK %ls exists already\n", dir), 1;
    for (i = 0; i < FILES; i++)
    {
        swprintf(name, MAX_PATH, i & 1 ? L"part %d of the assembly.sldprt" : L"icon%d.tmp", i);
        if (!create(name)) return printf("NOT OK could not create %ls\n", name), 1;
    }

    check("the same name", exists(L"part 17 of the assembly.sldprt"));
    check("another case", exists(L"PART 17 OF THE ASSEMBLY.SLDPRT") && exists(L"ICON18.TMP"));
    check("the beginning of a name", !exists(L"PART 17 OF THE ASSEMBLY.SLDPR") && !exists(L"ICON18.TM"));
    check("a name with one more character", !exists(L"PART 17 OF THE ASSEMBLY.SLDPRTX") && !exists(L"ICON18.TMPX"));
    check("a missing name", !exists(L"PART 99999 OF THE ASSEMBLY.SLDPRT") && !exists(L"ICON99999.TMP"));
    check("CREATE_NEW refuses another case", !create(L"ICON18.TMP") && GetLastError() == ERROR_FILE_EXISTS);

    create(L"Gr\u00f6\u00dfe \u0416.txt");
    check("letters outside of ASCII", exists(L"GR\u00d6\u00dfE \u0436.TXT") && !exists(L"GRO\u00dfE \u0436.TXT"));
    create(L"\u00e4.txt");
    check("a first letter outside of ASCII", exists(L"\u00c4.TXT") && !exists(L"A.TXT"));

    lstrcpyW(name, in_dir(L"part 21 of the assembly.sldprt"));
    if (GetShortPathNameW(name, short_name, MAX_PATH) && (p = wcsrchr(short_name, '\\')) && wcschr(p, '~'))
    {
        check("the short name", exists(p + 1));
        CharLowerW(p + 1);
        check("the short name in lower case", exists(p + 1));
        p[lstrlenW(p) - 5] ^= 1;
        lstrcpyW(name, p + 1);
        check("a wrong short name", !exists(name) || lstrcmpiW(name, L"part~1.sld"));
    }
    else printf("       no short names here\n");

    CreateDirectoryW(in_dir(L"Target"), NULL);
    create(L"Target\\Inside.txt");
    if (create_link(L"Link", L"Target"))
    {
        check("through a link", exists(L"Link\\Inside.txt"));
        check("through a link in another case", exists(L"LINK\\INSIDE.TXT"));
        check("the link itself in another case", GetFileAttributesW(in_dir(L"LINK")) != INVALID_FILE_ATTRIBUTES &&
              (GetFileAttributesW(in_dir(L"LINK")) & FILE_ATTRIBUTE_REPARSE_POINT));
        file = CreateFileW(in_dir(L"lINK"), GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        check("opening the link itself in another case", file != INVALID_HANDLE_VALUE);
        CloseHandle(file);
    }
    else check("creating a link", FALSE);

    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&start);
    for (i = 0; i < 200; i++)
    {
        swprintf(name, MAX_PATH, i & 1 ? L"missing %d.sldprt" : L"miss%d.tmp", i);
        found += exists(name);
    }
    QueryPerformanceCounter(&end);
    check("no missing name was found", !found);
    printf("       %.0f us for a missing name in a folder with %d files\n", (end.QuadPart - start.QuadPart) * 1e6 / freq.QuadPart / 200, FILES);

    RemoveDirectoryW(in_dir(L"Link"));
    DeleteFileW(in_dir(L"Target\\Inside.txt"));
    RemoveDirectoryW(in_dir(L"Target"));
    DeleteFileW(in_dir(L"Gr\u00f6\u00dfe \u0416.txt"));
    DeleteFileW(in_dir(L"\u00e4.txt"));
    for (i = 0; i < FILES; i++)
    {
        swprintf(name, MAX_PATH, i & 1 ? L"part %d of the assembly.sldprt" : L"icon%d.tmp", i);
        DeleteFileW(in_dir(name));
    }
    check("everything deleted", RemoveDirectoryW(dir));
    return failures != 0;
}
