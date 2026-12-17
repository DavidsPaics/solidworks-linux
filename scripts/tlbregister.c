#define COBJMACROS
#include <stdio.h>
#include <windows.h>
#include <ole2.h>
#include <oleauto.h>

int wmain(int argc, wchar_t **argv)
{
    ITypeLib *library;
    HRESULT result;

    if (argc != 2)
    {
        fputs("Usage: tlbregister.exe <file.tlb|dll>\n", stderr);
        return 2;
    }

    result = OleInitialize(NULL);
    if (FAILED(result))
    {
        fprintf(stderr, "OleInitialize failed (0x%08lx)\n", (unsigned long)result);
        return 1;
    }

    result = LoadTypeLibEx(argv[1], REGKIND_REGISTER, &library);
    if (SUCCEEDED(result))
        ITypeLib_Release(library);
    else
        fprintf(stderr, "LoadTypeLibEx failed (0x%08lx)\n", (unsigned long)result);
    OleUninitialize();
    return FAILED(result) ? 1 : 0;
}
