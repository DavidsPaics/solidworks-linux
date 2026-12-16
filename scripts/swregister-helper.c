#define COBJMACROS
#include <stdio.h>
#include <wchar.h>
#include <windows.h>
#include <msi.h>
#include <ole2.h>
#include <oleauto.h>

static int register_tlb(const WCHAR *path)
{
    ITypeLib *library;
    HRESULT result;

    result = OleInitialize(NULL);
    if (FAILED(result))
    {
        fprintf(stderr, "OleInitialize failed (0x%08lx)\n", (unsigned long)result);
        return 1;
    }

    result = LoadTypeLibEx(path, REGKIND_REGISTER, &library);
    if (SUCCEEDED(result))
        ITypeLib_Release(library);
    else
        fprintf(stderr, "LoadTypeLibEx failed (0x%08lx)\n", (unsigned long)result);
    OleUninitialize();
    return FAILED(result) ? 1 : 0;
}

static int list_components(const WCHAR *product, int count, WCHAR **components)
{
    WCHAR path[32768];
    char utf8[3 * ARRAYSIZE(path)];

    for (int i = 0; i < count; ++i)
    {
        DWORD length = ARRAYSIZE(path), attributes;
        INSTALLSTATE state;

        state = MsiGetComponentPathW(product, components[i], path, &length);
        if (state == INSTALLSTATE_MOREDATA)
        {
            fprintf(stderr, "Installed path too long for component %ls\n", components[i]);
            return 1;
        }
        if (state != INSTALLSTATE_LOCAL) continue;

        attributes = GetFileAttributesW(path);
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path, -1, utf8, sizeof(utf8), NULL, NULL))
        {
            fprintf(stderr, "Cannot encode installed path for component %ls\n", components[i]);
            return 1;
        }
        if (printf("%ls\t%s\n", components[i], utf8) < 0) return 1;
    }
    return fflush(stdout) == EOF;
}

int wmain(int argc, WCHAR **argv)
{
    if (argc == 3 && !wcscmp(argv[1], L"--register-tlb")) return register_tlb(argv[2]);
    if (argc >= 4 && !wcscmp(argv[1], L"--components")) return list_components(argv[2], argc - 3, argv + 3);

    fputs("Usage: swregister-helper.exe --register-tlb <file.tlb|dll>\n"
          "       swregister-helper.exe --components <product-code> <component-id> ...\n", stderr);
    return 2;
}
