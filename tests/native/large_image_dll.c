/*
 * The library for large_image.c: larger than 128 MB, with a read-only section that is not page-aligned in
 * the file and has relocations.
 *
 * x86_64-w64-mingw32-gcc -O2 -shared -Wl,--file-alignment,512 -o large.dll large_image_dll.c
 */
#ifdef _WIN64
#define POINTER ".quad"
#define SYMBOL(name) name
#else
#define POINTER ".long"
#define SYMBOL(name) "_" name
#endif

__asm__(".section .rdata,\"dr\"\n"
        ".balign 16\n"
        ".globl " SYMBOL("numbers") "\n" SYMBOL("numbers") ":\n"
        ".set i, 0\n.rept 65536\n.long i * i\n.set i, i + 1\n.endr\n"
        ".globl " SYMBOL("pointers") "\n" SYMBOL("pointers") ":\n"
        ".set i, 0\n.rept 65536\n" POINTER " " SYMBOL("numbers") " + i * 4\n.set i, i + 1\n.endr\n"
        ".text\n");

extern const unsigned int numbers[65536];
extern const unsigned int *const pointers[65536];

__declspec(dllexport) char space[0x8000000];
__declspec(dllexport) const unsigned int *get_numbers(void) { return numbers; }
__declspec(dllexport) const unsigned int *const *get_pointers(void) { return pointers; }
