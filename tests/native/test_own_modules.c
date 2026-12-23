/* Looking up the modules of the calling process through a real handle must be correct and quick.
 *
 * .NET's Process.Modules does this for each module of SOLIDWORKS (more than 500).
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_own_modules.exe test_own_modules.c -lpsapi
 */
#include <windows.h>
#include <psapi.h>
#include <stdio.h>

static int failures;

static void check( int ok, const char *what, unsigned long value )
{
    printf( "%s: %s (%lu)\n", ok ? "ok" : "FAILED", what, value );
    if (!ok) failures++;
}

int main(void)
{
    static const char *const names[] = { "comctl32", "comdlg32", "crypt32", "d3d11", "d3d9", "dbghelp", "dinput8",
        "dnsapi", "dsound", "dwrite", "gdiplus", "iphlpapi", "mshtml", "msi", "msvcp140", "msxml3", "msxml6", "netapi32",
        "opengl32", "propsys", "riched20", "rsaenh", "secur32", "setupapi", "shdocvw", "urlmon", "uxtheme", "wbemprox",
        "windowscodecs", "winhttp", "wininet", "winmm", "winspool.drv", "wintrust", "wldap32", "xmllite" };
    HMODULE modules[1024];
    HANDLE process, limited;
    DWORD needed = 0, count, start, elapsed;
    unsigned int i, pass, wrong = 0;
    MODULEINFO info;

    for (i = 0; i < ARRAYSIZE(names); i++) LoadLibraryA( names[i] );
    process = OpenProcess( PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, GetCurrentProcessId() );
    check( EnumProcessModules( process, modules, sizeof(modules), &needed ), "list modules", GetLastError() );
    count = needed / sizeof(HMODULE);
    check( count > 40, "number of modules", count );

    start = GetTickCount();
    for (pass = 0; pass < 10; pass++)
    {
        for (i = 0; i < count; i++)
        {
            IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((char *)modules[i] + ((IMAGE_DOS_HEADER *)modules[i])->e_lfanew);
            WCHAR base[MAX_PATH], path[MAX_PATH], expected[MAX_PATH], *file;

            GetModuleFileNameW( modules[i], expected, MAX_PATH );
            file = wcsrchr( expected, '\\' ) + 1;
            if (!GetModuleInformation( process, modules[i], &info, sizeof(info) ) || info.lpBaseOfDll != modules[i] ||
                info.SizeOfImage != nt->OptionalHeader.SizeOfImage) wrong++;
            if (!GetModuleBaseNameW( process, modules[i], base, MAX_PATH ) || lstrcmpiW( base, file )) wrong++;
            if (!GetModuleFileNameExW( process, modules[i], path, MAX_PATH ) || lstrcmpiW( path, expected )) wrong++;
        }
    }
    elapsed = GetTickCount() - start;
    check( !wrong, "wrong answers", wrong );
    check( elapsed < 1500, "milliseconds for ten passes", elapsed );

    SetLastError( 0 );
    check( !GetModuleInformation( process, (HMODULE)0x10, &info, sizeof(info) ), "unknown module is refused", GetLastError() );
    limited = OpenProcess( PROCESS_QUERY_INFORMATION, FALSE, GetCurrentProcessId() );
    SetLastError( 0 );
    check( limited && !GetModuleInformation( limited, modules[0], &info, sizeof(info) ), "handle without read access is refused", GetLastError() );
    return failures != 0;
}
