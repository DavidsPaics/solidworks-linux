/*
 * Calls methods in another apartment whose parameters have neither [in] nor [out] in the type library.
 * SOLIDWORKS' surface server (sldsurfacing.exe) is described that way. Pointers have to work in both
 * directions then: the method sees the caller's value, and the caller sees the method's value.
 *
 * The test registers a type library of its own and removes it again.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o nodirection.exe nodirection.c -loleaut32 -lole32 -luuid
 */
#define COBJMACROS
#include <windows.h>
#include <oleauto.h>
#include <stdio.h>

static const GUID lib_guid = {0x7b3a1f52, 0x9c0e, 0x4c55, {0xa1, 0x11, 0x5e, 0x0c, 0x77, 0x21, 0x40, 0x11}};
static const GUID IID_ITest = {0x7b3a1f52, 0x9c0e, 0x4c55, {0xa1, 0x11, 0x5e, 0x0c, 0x77, 0x21, 0x40, 0x12}};
static int failures;

static void check(BOOL ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) failures++;
}

typedef struct ITest ITest;
typedef struct
{
    HRESULT (WINAPI *QueryInterface)(ITest *, REFIID, void **);
    ULONG (WINAPI *AddRef)(ITest *);
    ULONG (WINAPI *Release)(ITest *);
    HRESULT (WINAPI *number)(ITest *, LONG *);
    HRESULT (WINAPI *real)(ITest *, double *);
    HRESULT (WINAPI *string)(ITest *, BSTR *);
    HRESULT (WINAPI *variant)(ITest *, VARIANT *);
    HRESULT (WINAPI *get_object)(ITest *, IUnknown **);
    HRESULT (WINAPI *get_test)(ITest *, ITest **);
    HRESULT (WINAPI *give_object)(ITest *, IUnknown *, LONG *);
    HRESULT (WINAPI *give_test)(ITest *, ITest *, LONG *);
    HRESULT (WINAPI *plain)(ITest *, LONG, BSTR, double, LONG *);
} ITestVtbl;
struct ITest { const ITestVtbl *vtbl; };

static LONG seen_number, seen_object, seen_string, seen_variant;
static double seen_real;

static HRESULT WINAPI test_QueryInterface(ITest *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_ITest))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI test_AddRef(ITest *iface) { return 2; }
static ULONG WINAPI test_Release(ITest *iface) { return 1; }

static HRESULT WINAPI test_number(ITest *iface, LONG *p) { seen_number = *p; *p = 42; return S_OK; }
static HRESULT WINAPI test_real(ITest *iface, double *p) { seen_real = *p; *p = 2.5; return S_OK; }
static HRESULT WINAPI test_string(ITest *iface, BSTR *p)
{
    seen_string = *p && !wcscmp(*p, L"there");
    SysFreeString(*p);
    *p = SysAllocString(L"and back");
    return S_OK;
}
static HRESULT WINAPI test_variant(ITest *iface, VARIANT *p)
{
    seen_variant = V_VT(p) == VT_I4 ? V_I4(p) : -1;
    VariantClear(p);
    V_VT(p) = VT_R8;
    V_R8(p) = 1.25;
    return S_OK;
}
static HRESULT WINAPI test_get_object(ITest *iface, IUnknown **p) { seen_object = *p != NULL; *p = (IUnknown *)iface; return S_OK; }
static HRESULT WINAPI test_get_test(ITest *iface, ITest **p) { seen_object = *p != NULL; *p = iface; return S_OK; }
static HRESULT WINAPI test_give_object(ITest *iface, IUnknown *p, LONG *ret) { *ret = p ? 7 : 8; return S_OK; }
static HRESULT WINAPI test_give_test(ITest *iface, ITest *p, LONG *ret) { *ret = p ? 7 : 8; return S_OK; }
static HRESULT WINAPI test_plain(ITest *iface, LONG a, BSTR b, double c, LONG *ret)
{
    *ret = a == 5 && b && !wcscmp(b, L"text") && c == 0.5 ? 1 : 2;
    return S_OK;
}

static const ITestVtbl vtbl = {test_QueryInterface, test_AddRef, test_Release, test_number, test_real, test_string,
        test_variant, test_get_object, test_get_test, test_give_object, test_give_test, test_plain};
static ITest object = {&vtbl};

static HRESULT write_library(const WCHAR *path)
{
    static TYPEDESC t_long = {.vt = VT_I4}, t_double = {.vt = VT_R8}, t_bstr = {.vt = VT_BSTR},
            t_variant = {.vt = VT_VARIANT}, t_unknown = {.vt = VT_UNKNOWN}, t_test = {.vt = VT_USERDEFINED},
            t_test_ptr = {{.lptdesc = &t_test}, VT_PTR};
#define PTR(x) {{.lptdesc = &x}, VT_PTR}
    const struct { const WCHAR *name; int count; TYPEDESC params[4]; } methods[] =
    {
        {L"number", 1, {PTR(t_long)}},
        {L"real", 1, {PTR(t_double)}},
        {L"string", 1, {PTR(t_bstr)}},
        {L"variant", 1, {PTR(t_variant)}},
        {L"get_object", 1, {PTR(t_unknown)}},
        {L"get_test", 1, {PTR(t_test_ptr)}},
        {L"give_object", 2, {{.vt = VT_UNKNOWN}, PTR(t_long)}},
        {L"give_test", 2, {PTR(t_test), PTR(t_long)}},
        {L"plain", 4, {{.vt = VT_I4}, {.vt = VT_BSTR}, {.vt = VT_R8}, PTR(t_long)}},
    };
    ITypeInfo *unk_info, *self;
    ICreateTypeInfo *info;
    ICreateTypeLib2 *lib;
    ITypeLib *stdole;
    HREFTYPE ref;
    HRESULT hr;
    unsigned int i;
    int j;

    if (FAILED(hr = LoadTypeLib(L"stdole2.tlb", &stdole))) return hr;
    if (FAILED(hr = ITypeLib_GetTypeInfoOfGuid(stdole, &IID_IUnknown, &unk_info))) return hr;
    if (FAILED(hr = CreateTypeLib2(sizeof(void *) == 8 ? SYS_WIN64 : SYS_WIN32, path, &lib))) return hr;
    ICreateTypeLib2_SetName(lib, (WCHAR *)L"swlDirectionTest");
    ICreateTypeLib2_SetGuid(lib, &lib_guid);
    ICreateTypeLib2_SetVersion(lib, 1, 0);
    ICreateTypeLib2_SetLcid(lib, LOCALE_NEUTRAL);
    ICreateTypeLib2_CreateTypeInfo(lib, (WCHAR *)L"ITest", TKIND_INTERFACE, &info);
    ICreateTypeInfo_SetGuid(info, &IID_ITest);
    ICreateTypeInfo_SetTypeFlags(info, TYPEFLAG_FOLEAUTOMATION);
    ICreateTypeInfo_AddRefTypeInfo(info, unk_info, &ref);
    ICreateTypeInfo_AddImplType(info, 0, ref);
    ICreateTypeInfo_QueryInterface(info, &IID_ITypeInfo, (void **)&self);
    ICreateTypeInfo_AddRefTypeInfo(info, self, &t_test.hreftype);
    for (i = 0; i < ARRAYSIZE(methods); i++)
    {
        ELEMDESC params[4] = {0};
        FUNCDESC func = {.memid = i + 1, .lprgelemdescParam = params, .funckind = FUNC_PUREVIRTUAL,
                .invkind = INVOKE_FUNC, .callconv = CC_STDCALL, .cParams = methods[i].count,
                .elemdescFunc.tdesc.vt = VT_HRESULT};

        for (j = 0; j < methods[i].count; j++) params[j].tdesc = methods[i].params[j];
        hr = ICreateTypeInfo_AddFuncDesc(info, i, &func);
        if (FAILED(hr)) printf("AddFuncDesc %ls %#lx\n", methods[i].name, hr);
        ICreateTypeInfo_SetFuncAndParamNames(info, i, (WCHAR **)&methods[i].name, 1);
    }
    ICreateTypeInfo_LayOut(info);
    hr = ICreateTypeLib2_SaveAllChanges(lib);
    ITypeInfo_Release(self);
    ICreateTypeInfo_Release(info);
    ICreateTypeLib2_Release(lib);
    ITypeInfo_Release(unk_info);
    ITypeLib_Release(stdole);
    return hr;
}

typedef HRESULT (WINAPI *register_func)(ITypeLib *, WCHAR *, WCHAR *);
typedef HRESULT (WINAPI *unregister_func)(REFGUID, WORD, WORD, LCID, SYSKIND);
static unregister_func unregister;

static HRESULT register_library(const WCHAR *path)
{
    HMODULE oleaut = GetModuleHandleA("oleaut32.dll");
    register_func reg = (register_func)(void *)GetProcAddress(oleaut, "RegisterTypeLibForUser");
    ITypeLib *lib;
    HRESULT hr;

    /* for the user only: this needs no administrator */
    unregister = (unregister_func)(void *)GetProcAddress(oleaut, "UnRegisterTypeLibForUser");
    if (FAILED(hr = LoadTypeLibEx(path, REGKIND_NONE, &lib))) return hr;
    hr = reg ? reg(lib, (WCHAR *)path, NULL) : E_NOTIMPL;
    if (FAILED(hr))
    {
        unregister = UnRegisterTypeLib;
        hr = RegisterTypeLib(lib, path, NULL);
    }
    ITypeLib_Release(lib);
    return hr;
}

static HANDLE ready, done;
static IStream *stream;

static DWORD WINAPI server(void *arg)
{
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    hr = CoMarshalInterThreadInterfaceInStream(&IID_ITest, (IUnknown *)&object, &stream);
    if (hr) printf("marshal %#lx\n", hr);
    SetEvent(ready);
    for (;;)
    {
        MSG msg;

        if (MsgWaitForMultipleObjects(1, &done, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0) break;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    CoUninitialize();
    return 0;
}

int main(void)
{
    WCHAR dir[MAX_PATH], path[MAX_PATH];
    ITest *test = NULL, *test2;
    IUnknown *unk;
    LONG number;
    double real;
    BSTR str, str2;
    VARIANT var;
    HANDLE thread;
    HRESULT hr;

    setvbuf(stdout, NULL, _IONBF, 0);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    GetTempPathW(MAX_PATH, dir);
    swprintf(path, MAX_PATH, L"%lsswl_dir_%lu.tlb", dir, GetCurrentProcessId());
    check(SUCCEEDED(write_library(path)), "write a type library without directions");
    check(SUCCEEDED(register_library(path)), "register it");

    ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    done = CreateEventW(NULL, FALSE, FALSE, NULL);
    thread = CreateThread(NULL, 0, server, NULL, 0, NULL);
    WaitForSingleObject(ready, INFINITE);
    hr = stream ? CoGetInterfaceAndReleaseStream(stream, &IID_ITest, (void **)&test) : E_FAIL;
    check(hr == S_OK && test && test != &object, "get a proxy");

    if (hr == S_OK)
    {
        number = 5;
        hr = test->vtbl->number(test, &number);
        printf("long *: hr %#lx, method saw %ld, caller got %ld\n", hr, seen_number, number);
        check(hr == S_OK && seen_number == 5 && number == 42, "a number goes both ways");

        real = 0.75;
        hr = test->vtbl->real(test, &real);
        printf("double *: hr %#lx, method saw %g, caller got %g\n", hr, seen_real, real);
        check(hr == S_OK && seen_real == 0.75 && real == 2.5, "a double goes both ways");

        str = SysAllocString(L"there");
        hr = test->vtbl->string(test, &str);
        printf("BSTR *: hr %#lx, method saw it %ld, caller got \"%ls\"\n", hr, seen_string, str);
        check(hr == S_OK && seen_string && str && !wcscmp(str, L"and back"), "a string goes both ways");
        SysFreeString(str);

        V_VT(&var) = VT_I4;
        V_I4(&var) = 9;
        hr = test->vtbl->variant(test, &var);
        printf("VARIANT *: hr %#lx, method saw %ld, caller got type %d\n", hr, seen_variant, V_VT(&var));
        check(hr == S_OK && seen_variant == 9 && V_VT(&var) == VT_R8 && V_R8(&var) == 1.25, "a variant goes both ways");
        VariantClear(&var);

        unk = NULL;
        hr = test->vtbl->get_object(test, &unk);
        check(hr == S_OK && unk && !seen_object, "an object comes back through IUnknown **");
        if (unk)
        {
            hr = test->vtbl->get_object(test, &unk);
            check(hr == S_OK && unk && seen_object, "an object goes in through IUnknown ** and one comes back");
            if (unk) IUnknown_Release(unk);
        }

        test2 = NULL;
        hr = test->vtbl->get_test(test, &test2);
        check(hr == S_OK && test2 && !seen_object, "an object comes back through an interface **");
        if (test2)
        {
            hr = test->vtbl->get_test(test, &test2);
            check(hr == S_OK && test2 && seen_object, "an object goes in through an interface ** and one comes back");
        }
        if (test2)
        {
            number = 1;
            hr = test2->vtbl->number(test2, &number);
            check(hr == S_OK && number == 42, "that object works");
            test2->vtbl->Release(test2);
        }

        number = 0;
        hr = test->vtbl->give_object(test, (IUnknown *)&object, &number);
        check(hr == S_OK && number == 7, "an object goes in as IUnknown *");
        number = 0;
        hr = test->vtbl->give_test(test, &object, &number);
        check(hr == S_OK && number == 7, "an object goes in as an interface *");
        number = 0;
        hr = test->vtbl->give_test(test, NULL, &number);
        check(hr == S_OK && number == 8, "no object goes in as NULL");

        str2 = SysAllocString(L"text");
        number = 0;
        hr = test->vtbl->plain(test, 5, str2, 0.5, &number);
        check(hr == S_OK && number == 1, "parameters that are no pointers go in");
        SysFreeString(str2);
        test->vtbl->Release(test);
    }

    SetEvent(done);
    WaitForSingleObject(thread, 5000);
    if (unregister)
    {
        hr = unregister(&lib_guid, 1, 0, LOCALE_NEUTRAL, sizeof(void *) == 8 ? SYS_WIN64 : SYS_WIN32);
        check(hr == S_OK, "unregister the library");
    }
    DeleteFileW(path);
    printf("%d failures\n", failures);
    return failures != 0;
}
