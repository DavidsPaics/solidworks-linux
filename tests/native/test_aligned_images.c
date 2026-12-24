/* Libraries whose sections are not page-aligned in the file: Wine keeps aligned copies of them (patch 0125).
 *
 * Writes such a library and checks that its content in memory is always the content of the file: after relocation,
 * after changes in memory, after the file was replaced, and in a second process. Works on Windows as well.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_aligned_images.exe test_aligned_images.c
 */
#include <windows.h>
#include <stdio.h>

#define TEXT_SIZE  0x20200  /* not a multiple of a page */
#define RDATA_SIZE 0x180000
#define TEXT_POS   0x400
#define RDATA_POS  (TEXT_POS + TEXT_SIZE)
#define RELOC_POS  (RDATA_POS + RDATA_SIZE)
#define TEXT_RVA   0x1000
#define RDATA_RVA  0x22000  /* Windows wants no gap after .text */
#define RELOC_RVA  (RDATA_RVA + RDATA_SIZE)
#define FILE_SIZE  (RELOC_POS + 0x200)
#define BASE       0x180000000ull
#define POINTERS   100

static BYTE image[FILE_SIZE];
static WCHAR path[MAX_PATH];
static int failures;

static void check(const char *what, BOOL ok)
{
    printf("%s %s\n", ok ? "ok    " : "NOT OK", what);
    if (!ok) failures++;
}

static void add_section(IMAGE_NT_HEADERS64 *nt, const char *name, DWORD rva, DWORD vsize, DWORD pos, DWORD size, DWORD flags)
{
    IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt) + nt->FileHeader.NumberOfSections++;

    memcpy(sec->Name, name, strlen(name));
    sec->Misc.VirtualSize = vsize;
    sec->VirtualAddress = rva;
    sec->PointerToRawData = pos;
    sec->SizeOfRawData = size;
    sec->Characteristics = flags;
}

/* a library with a function at the end of .text that returns "answer" */
static void build(BYTE seed, DWORD answer)
{
    IMAGE_DOS_HEADER *dos = (void *)image;
    IMAGE_NT_HEADERS64 *nt = (void *)(image + 0x80);
    IMAGE_BASE_RELOCATION *rel = (void *)(image + RELOC_POS);
    WORD *entry = (WORD *)(rel + 1);
    DWORD i;

    for (i = 0; i < FILE_SIZE; i++) image[i] = (i * 31 + (i >> 12) * 7 + seed) & 0xff;
    memset(image, 0, TEXT_POS);
    memset(image + RELOC_POS, 0, 0x200);
    dos->e_magic = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x80;
    nt->Signature = IMAGE_NT_SIGNATURE;
    nt->FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
    nt->FileHeader.SizeOfOptionalHeader = sizeof(nt->OptionalHeader);
    nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL | IMAGE_FILE_LARGE_ADDRESS_AWARE;
    nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    nt->OptionalHeader.ImageBase = BASE;
    nt->OptionalHeader.SectionAlignment = 0x1000;
    nt->OptionalHeader.FileAlignment = 0x200;
    nt->OptionalHeader.MajorOperatingSystemVersion = nt->OptionalHeader.MajorSubsystemVersion = 6;
    nt->OptionalHeader.SizeOfImage = RELOC_RVA + 0x1000;
    nt->OptionalHeader.SizeOfHeaders = TEXT_POS;
    nt->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_GUI;
    nt->OptionalHeader.DllCharacteristics = IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE | IMAGE_DLLCHARACTERISTICS_NX_COMPAT;
    nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = RELOC_RVA;
    nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size = sizeof(*rel) + POINTERS * sizeof(WORD);
    add_section(nt, ".text", TEXT_RVA, TEXT_SIZE, TEXT_POS, TEXT_SIZE, IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_EXECUTE);
    add_section(nt, ".rdata", RDATA_RVA, RDATA_SIZE, RDATA_POS, RDATA_SIZE, IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ);
    add_section(nt, ".reloc", RELOC_RVA, 0x200, RELOC_POS, 0x200, IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ);

    /* the first pointers of the second page of .rdata */
    rel->VirtualAddress = RDATA_RVA + 0x1000;
    rel->SizeOfBlock = sizeof(*rel) + POINTERS * sizeof(WORD);
    for (i = 0; i < POINTERS; i++)
    {
        entry[i] = (IMAGE_REL_BASED_DIR64 << 12) | (i * 8);
        *(ULONGLONG *)(image + RDATA_POS + 0x1000 + i * 8) = BASE + i;
    }
    image[TEXT_POS + TEXT_SIZE - 16] = 0xb8;  /* mov eax, answer; ret */
    memcpy(image + TEXT_POS + TEXT_SIZE - 15, &answer, sizeof(answer));
    image[TEXT_POS + TEXT_SIZE - 11] = 0xc3;
}

static BOOL write_file(void)
{
    DWORD done = 0;
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);

    if (file == INVALID_HANDLE_VALUE) return FALSE;
    WriteFile(file, image, FILE_SIZE, &done, NULL);
    CloseHandle(file);
    return done == FILE_SIZE;
}

/* compare the library in memory with "image" */
static BOOL same_content(const BYTE *module)
{
    static const BYTE zero[0x1000];
    DWORD i, tail = 0x1000 - (TEXT_SIZE & 0xfff);

    if (memcmp(module + TEXT_RVA, image + TEXT_POS, TEXT_SIZE)) return FALSE;
    if (memcmp(module + TEXT_RVA + TEXT_SIZE, zero, tail)) return FALSE;
    for (i = 0; i < POINTERS; i++)
        if (((ULONGLONG *)(module + RDATA_RVA + 0x1000))[i] != (ULONGLONG)(ULONG_PTR)module + i) return FALSE;
    if (memcmp(module + RDATA_RVA, image + RDATA_POS, 0x1000)) return FALSE;
    i = 0x1000 + POINTERS * 8;
    return !memcmp(module + RDATA_RVA + i, image + RDATA_POS + i, RDATA_SIZE - i);
}

static DWORD call(const BYTE *module)
{
    return ((DWORD (*)(void))(module + TEXT_RVA + TEXT_SIZE - 16))();
}

/* Wine only: find the aligned copy and check that it has the content of the current file */
static BOOL find_copy(WCHAR *name)
{
    static BYTE text[TEXT_SIZE];
    WCHAR *end;
    WIN32_FIND_DATAW data;
    HANDLE file;
    DWORD done = 0;

    if (!GetEnvironmentVariableW(L"WINECONFIGDIR", name, MAX_PATH - 100)) return FALSE;
    name[1] = '\\';  /* \??\unix\... -> \\?\unix\... */
    end = name + lstrlenW(name);
    lstrcpyW(end, L"\\aligned-images\\swl-aligned.dll-*");
    file = FindFirstFileW(name, &data);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    FindClose(file);
    lstrcpyW(end + 16, data.cFileName);
    file = CreateFileW(name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    SetFilePointer(file, 0x1000, NULL, FILE_BEGIN);
    ReadFile(file, text, TEXT_SIZE, &done, NULL);
    CloseHandle(file);
    return done == TEXT_SIZE && !memcmp(text, image + TEXT_POS, TEXT_SIZE);
}

int main(int argc, char **argv)
{
    BOOL wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != NULL;
    PROCESS_INFORMATION process;
    STARTUPINFOW startup = {sizeof(startup)};
    WCHAR command[MAX_PATH + 20], copy[MAX_PATH] = {0};
    BYTE *module, *other;
    DWORD old, code = 1;

    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    GetTempPathW(MAX_PATH - 20, path);
    lstrcatW(path, L"swl-aligned.dll");
    if (argc > 1)  /* second process */
    {
        build(1, 1234);
        module = (BYTE *)LoadLibraryW(path);
        return !(module && same_content(module) && call(module) == 1234);
    }

    build(1, 1234);
    if (!write_file()) return printf("NOT OK could not write the library\n"), 1;
    module = (BYTE *)LoadLibraryW(path);
    if (!module)
    {
        printf("NOT OK could not load the library: %lu\n", GetLastError());
        DeleteFileW(path);
        return 1;
    }
    check("content after loading", same_content(module));
    check("function runs", call(module) == 1234);
    if (wine) check("an aligned copy exists (Wine)", find_copy(copy));

    VirtualProtect(module + RDATA_RVA, 0x3000, PAGE_READWRITE, &old);
    memset(module + RDATA_RVA, 0xee, 0x3000);
    GetModuleFileNameW(NULL, command + 1, MAX_PATH);
    command[0] = '"';
    lstrcatW(command, L"\" child");
    if (CreateProcessW(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process))
    {
        WaitForSingleObject(process.hProcess, 30000);
        GetExitCodeProcess(process.hProcess, &code);
    }
    check("changes in memory don't reach another process", !code);
    FreeLibrary((HMODULE)module);
    module = (BYTE *)LoadLibraryW(path);
    check("changes in memory are gone after loading again", module && same_content(module));

    /* take its address, so that it is relocated */
    if (module) FreeLibrary((HMODULE)module);
    other = VirtualAlloc(module, 0x10000, MEM_RESERVE, PAGE_NOACCESS);
    module = (BYTE *)LoadLibraryW(path);
    check("content at another address", module && module != other && same_content(module) && call(module) == 1234);
    if (module) FreeLibrary((HMODULE)module);

    build(77, 4321);
    check("replacing the file", write_file());
    module = (BYTE *)LoadLibraryW(path);
    check("content of the new file", module && same_content(module) && call(module) == 4321);
    if (wine) check("a new copy exists (Wine)", find_copy(copy));
    if (module) FreeLibrary((HMODULE)module);
    DeleteFileW(path);
    if (copy[0]) DeleteFileW(copy);
    return failures != 0;
}
