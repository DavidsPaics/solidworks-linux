/*
 * Sections of a very large library that are not page-aligned in the file are shared between the processes.
 * The content has to be right, also after relocation and after a write in one of them.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o large_image.exe large_image.c
 * large_image.exe LARGE.DLL [SECONDS]: with SECONDS, the program waits before it ends
 */
#include <windows.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    const unsigned int *(*get_numbers)(void), *numbers;
    const unsigned int *const *(*get_pointers)(void), *const *pointers;
    int i, failures = 0;
    HMODULE module;
    DWORD old;

    if (!(module = LoadLibraryA(argv[1])))
    {
        printf("FAIL: error %lu\n", GetLastError());
        return 1;
    }
    get_numbers = (void *)GetProcAddress(module, "get_numbers");
    get_pointers = (void *)GetProcAddress(module, "get_pointers");
    numbers = get_numbers();
    pointers = get_pointers();
    for (i = 0; i < 65536; i++) if (numbers[i] != (unsigned int)i * i || pointers[i] != numbers + i) failures++;
    printf("%s: base %p, %d wrong values\n", failures ? "FAIL" : "ok", module, failures);

    /* a write must stay in this process; the next one checks the values again */
    VirtualProtect((void *)numbers, 0x10000, PAGE_READWRITE, &old);
    memset((void *)numbers, 0xcc, 0x10000);
    fflush(stdout);
    Sleep(argc > 2 ? atoi(argv[2]) * 1000 : 0);
    return failures != 0;
}
