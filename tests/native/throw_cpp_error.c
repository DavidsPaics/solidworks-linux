/*
 * std::_Throw_Cpp_error throws a std::system_error. The C++ runtime calls it for errors of threads,
 * mutexes and condition variables.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o throw_cpp_error.exe throw_cpp_error.c
 */
#include <windows.h>
#include <setjmp.h>
#include <stdio.h>

#define CXX_EXCEPTION 0xe06d7363

static jmp_buf caught;
static int error_code;

static LONG CALLBACK handler(EXCEPTION_POINTERS *info)
{
    EXCEPTION_RECORD *rec = info->ExceptionRecord;

    if (rec->ExceptionCode != CXX_EXCEPTION) return EXCEPTION_CONTINUE_SEARCH;
    /* std::exception (three pointers wide), then std::error_code */
    error_code = *(int *)(rec->ExceptionInformation[1] + 3 * sizeof(void *));
    longjmp(caught, 1);
}

int main(void)
{
    static const char *const dlls[] = {"msvcp110.dll", "msvcp120.dll", "msvcp140.dll", "msvcp_win.dll"};
    /* busy, invalid argument, no such process, not enough memory, not permitted, deadlock, try again */
    static const int expected[] = {16, 22, 3, 12, 1, 36, 11};
    int i, j, failures = 0;

    AddVectoredExceptionHandler(1, handler);
    for (i = 0; i < ARRAYSIZE(dlls); i++)
    {
        void (__cdecl *throw_error)(int) = (void *)GetProcAddress(LoadLibraryA(dlls[i]), "?_Throw_Cpp_error@std@@YAXH@Z");

        for (j = 0; j < ARRAYSIZE(expected); j++)
        {
            error_code = -1;
            if (throw_error && !setjmp(caught)) throw_error(j);
            if (error_code == expected[j]) continue;
            printf("FAIL: %s, error %d: code %d instead of %d\n", dlls[i], j, error_code, expected[j]);
            failures++;
        }
    }
    if (!failures) printf("ok: all errors have the right code\n");
    return failures != 0;
}
