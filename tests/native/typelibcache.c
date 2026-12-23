/*
 * Hands an object over to another apartment again and again. For that, COM needs the type library that
 * describes its interface. Loading a large library takes long, so it must not happen for every object.
 * If the file was changed in the meantime, the new content counts.
 *
 * The test registers a library of its own and removes it again.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o typelibcache.exe typelibcache.c -loleaut32 -lole32 -luuid
 */
#define COBJMACROS
#include <windows.h>
#include <oleauto.h>
#include <stdio.h>

static const GUID lib_guid = {0x7b3a1f52, 0x9c0e, 0x4c55, {0xa1, 0x11, 0x5e, 0x0c, 0x77, 0x21, 0x40, 0x01}};
static const GUID iid_first = {0x7b3a1f52, 0x9c0e, 0x4c55, {0xa1, 0x11, 0x5e, 0x0c, 0x77, 0x21, 0x40, 0x02}};
static const GUID iid_second = {0x7b3a1f52, 0x9c0e, 0x4c55, {0xa1, 0x11, 0x5e, 0x0c, 0x77, 0x21, 0x40, 0x03}};
static int failures;

static void check(BOOL ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) failures++;
}

static double now(void)
{
    LARGE_INTEGER freq, count;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&count);
    return count.QuadPart * 1000.0 / freq.QuadPart;
}

/* an object that has every interface of the test library; they are all plain IDispatch */
static HRESULT WINAPI obj_QueryInterface(IDispatch *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDispatch)
            || IsEqualGUID(iid, &iid_first) || IsEqualGUID(iid, &iid_second))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI obj_AddRef(IDispatch *iface) { return 2; }
static ULONG WINAPI obj_Release(IDispatch *iface) { return 1; }
static HRESULT WINAPI obj_GetTypeInfoCount(IDispatch *iface, UINT *count) { *count = 0; return S_OK; }
static HRESULT WINAPI obj_GetTypeInfo(IDispatch *iface, UINT i, LCID lcid, ITypeInfo **info) { return E_NOTIMPL; }
static HRESULT WINAPI obj_GetIDsOfNames(IDispatch *iface, REFIID iid, LPOLESTR *names, UINT count, LCID lcid,
        DISPID *ids) { return E_NOTIMPL; }
static HRESULT WINAPI obj_Invoke(IDispatch *iface, DISPID id, REFIID iid, LCID lcid, WORD flags,
        DISPPARAMS *params, VARIANT *result, EXCEPINFO *except, UINT *err) { return E_NOTIMPL; }
static IDispatchVtbl vtbl = {obj_QueryInterface, obj_AddRef, obj_Release, obj_GetTypeInfoCount, obj_GetTypeInfo,
        obj_GetIDsOfNames, obj_Invoke};
static IDispatch obj = {&vtbl};

static HRESULT write_library(const WCHAR *path, const GUID *iid, int count)
{
    ITypeInfo *disp_info;
    ITypeLib *stdole;
    ICreateTypeLib2 *lib;
    HRESULT hr;
    int i, j;

    if (FAILED(hr = LoadTypeLib(L"stdole2.tlb", &stdole))) return hr;
    ITypeLib_GetTypeInfoOfGuid(stdole, &IID_IDispatch, &disp_info);
    if (FAILED(hr = CreateTypeLib2(sizeof(void *) == 8 ? SYS_WIN64 : SYS_WIN32, path, &lib))) return hr;
    ICreateTypeLib2_SetName(lib, (WCHAR *)L"swlTest");
    ICreateTypeLib2_SetGuid(lib, &lib_guid);
    ICreateTypeLib2_SetVersion(lib, 1, 0);
    ICreateTypeLib2_SetLcid(lib, LOCALE_NEUTRAL);
    for (i = 0; i < count; i++)
    {
        GUID guid = *iid;
        ICreateTypeInfo *info;
        WCHAR name[32];
        HREFTYPE ref;

        if (i) guid.Data1 = 0x10000000 + i;
        swprintf(name, 32, L"IThing%d", i);
        if (FAILED(hr = ICreateTypeLib2_CreateTypeInfo(lib, name, TKIND_INTERFACE, &info))) break;
        ICreateTypeInfo_SetGuid(info, &guid);
        ICreateTypeInfo_SetTypeFlags(info, TYPEFLAG_FOLEAUTOMATION | TYPEFLAG_FDISPATCHABLE);
        ICreateTypeInfo_AddRefTypeInfo(info, disp_info, &ref);
        ICreateTypeInfo_AddImplType(info, 0, ref);
        for (j = 0; j < 8; j++)
        {
            FUNCDESC func = {.memid = j + 1, .funckind = FUNC_PUREVIRTUAL, .invkind = INVOKE_FUNC,
                    .callconv = CC_STDCALL, .elemdescFunc.tdesc.vt = VT_HRESULT};
            WCHAR method[32], *names = method;

            swprintf(method, 32, L"Method%d_%d", i, j);
            ICreateTypeInfo_AddFuncDesc(info, j, &func);
            ICreateTypeInfo_SetFuncAndParamNames(info, j, &names, 1);
        }
        ICreateTypeInfo_LayOut(info);
        ICreateTypeInfo_Release(info);
    }
    if (SUCCEEDED(hr)) hr = ICreateTypeLib2_SaveAllChanges(lib);
    ICreateTypeLib2_Release(lib);
    ITypeInfo_Release(disp_info);
    ITypeLib_Release(stdole);
    return hr;
}

/* for the user only: this needs no administrator */
static HRESULT register_library(const WCHAR *path)
{
    HRESULT (WINAPI *reg)(ITypeLib *, OLECHAR *, OLECHAR *);
    ITypeLib *lib;
    HRESULT hr;

    reg = (void *)GetProcAddress(GetModuleHandleA("oleaut32.dll"), "RegisterTypeLibForUser");
    if (!reg) return E_NOTIMPL;
    if (FAILED(hr = LoadTypeLibEx(path, REGKIND_NONE, &lib))) return hr;
    hr = reg(lib, (WCHAR *)path, NULL);
    ITypeLib_Release(lib);
    return hr;
}

/* reads the library from its file, so the file must still be there */
static HRESULT unregister_library(void)
{
    HRESULT (WINAPI *unreg)(REFGUID, WORD, WORD, LCID, SYSKIND);

    unreg = (void *)GetProcAddress(GetModuleHandleA("oleaut32.dll"), "UnRegisterTypeLibForUser");
    if (!unreg) return E_NOTIMPL;
    return unreg(&lib_guid, 1, 0, LOCALE_NEUTRAL, sizeof(void *) == 8 ? SYS_WIN64 : SYS_WIN32);
}

/* creates the stub, which needs the type library, and destroys it again */
static HRESULT hand_over(const GUID *iid)
{
    LARGE_INTEGER zero = {{0}};
    IStream *stream;
    HRESULT hr;

    CreateStreamOnHGlobal(NULL, TRUE, &stream);
    hr = CoMarshalInterface(stream, iid, (IUnknown *)&obj, MSHCTX_INPROC, NULL, MSHLFLAGS_NORMAL);
    IStream_Seek(stream, zero, STREAM_SEEK_SET, NULL);
    if (SUCCEEDED(hr)) CoReleaseMarshalData(stream);
    IStream_Release(stream);
    return hr;
}

int main(void)
{
    WCHAR dir[MAX_PATH], path[MAX_PATH];
    double start, load, first, again = 0;
    ITypeLib *lib;
    HRESULT hr;
    int i;

    setvbuf(stdout, NULL, _IONBF, 0);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    GetTempPathW(MAX_PATH, dir);
    swprintf(path, MAX_PATH, L"%lsswl_tlb_%lu.tlb", dir, GetCurrentProcessId());

    check(SUCCEEDED(write_library(path, &iid_first, 3000)), "write a large library");
    check(SUCCEEDED(register_library(path)), "register it");
    start = now();
    hr = LoadTypeLibEx(path, REGKIND_NONE, &lib);
    if (SUCCEEDED(hr)) check(!ITypeLib_Release(lib), "the last release frees the library");
    load = now() - start;

    start = now();
    hr = hand_over(&iid_first);
    first = now() - start;
    if (hr) printf("hr %#lx\n", hr);
    check(hr == S_OK, "hand over an object");
    for (i = 0; i < 20; i++)
    {
        start = now();
        if (hand_over(&iid_first)) break;
        again += (now() - start) / 20;
    }
    check(i == 20, "hand it over 20 more times");
    printf("loading the library %.1f ms, first object %.1f ms, every other object %.2f ms\n", load, first, again);
    check(i == 20 && again < load / 4, "the library is not loaded for every object");

    check(unregister_library() == S_OK, "unregister it");
    check(DeleteFileW(path), "the file is not locked");
    check(SUCCEEDED(write_library(path, &iid_second, 1)), "write another library to the same file");
    check(SUCCEEDED(register_library(path)), "register it");
    check(hand_over(&iid_second) == S_OK, "an interface of the new library works");

    check(unregister_library() == S_OK, "unregister it");
    DeleteFileW(path);
    printf("%d failures\n", failures);
    return failures != 0;
}
