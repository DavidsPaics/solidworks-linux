/* An automation server whose class also has a handler (InprocHandler32 = ole32.dll), as MFC registers it.
 * CoCreateInstance gives the handler, OleRun starts the server, and IDispatch then has to come from the server.
 *
 * The test registers itself as such a server for the current user, and removes that at the end. Wine only looks at
 * the registrations for all users, so it is registered there in Wine. No window.
 *
 * x86_64-w64-mingw32-gcc -O2 -municode -o test_handler_dispatch.exe test_handler_dispatch.c -lole32 -loleaut32 -luuid
 */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

DEFINE_GUID(CLSID_Test, 0x5b1c2f7a, 0x3d0e, 0x4c55, 0x9a, 0x61, 0x7e, 0x12, 0x43, 0x90, 0xb7, 0x1d);
#define KEY L"Software\\Classes\\CLSID\\{5B1C2F7A-3D0E-4C55-9A61-7E124390B71D}"

static const IID no_iid;
static DWORD main_thread;
static int failed;
static LONG objects;
static HKEY root = HKEY_CURRENT_USER;

/* the object: IDispatch only, one method that adds 1 to its argument */
static HRESULT WINAPI disp_QueryInterface(IDispatch *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDispatch)) return E_NOINTERFACE;
    *out = iface;
    IDispatch_AddRef(iface);
    return S_OK;
}
static ULONG WINAPI disp_AddRef(IDispatch *iface) { return InterlockedIncrement(&objects); }
static ULONG WINAPI disp_Release(IDispatch *iface)
{
    ULONG refs = InterlockedDecrement(&objects);
    if (!refs) PostThreadMessageW(main_thread, WM_QUIT, 0, 0);
    return refs;
}
static HRESULT WINAPI disp_GetTypeInfoCount(IDispatch *iface, UINT *count) { *count = 0; return S_OK; }
static HRESULT WINAPI disp_GetTypeInfo(IDispatch *iface, UINT index, LCID lcid, ITypeInfo **info) { return E_NOTIMPL; }
static HRESULT WINAPI disp_GetIDsOfNames(IDispatch *iface, REFIID iid, LPOLESTR *names, UINT count, LCID lcid, DISPID *id)
{
    *id = 7;
    return S_OK;
}
static HRESULT WINAPI disp_Invoke(IDispatch *iface, DISPID id, REFIID iid, LCID lcid, WORD flags, DISPPARAMS *params,
                                  VARIANT *result, EXCEPINFO *info, UINT *error)
{
    if (id != 7 || params->cArgs != 1) return DISP_E_MEMBERNOTFOUND;
    if (result)
    {
        V_VT(result) = VT_I4;
        V_I4(result) = V_I4(&params->rgvarg[0]) + 1;
    }
    return S_OK;
}
static IDispatchVtbl disp_vtbl = {disp_QueryInterface, disp_AddRef, disp_Release, disp_GetTypeInfoCount,
                                  disp_GetTypeInfo, disp_GetIDsOfNames, disp_Invoke};
static IDispatch object = {&disp_vtbl};

static HRESULT WINAPI cf_QueryInterface(IClassFactory *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IClassFactory)) return E_NOINTERFACE;
    *out = iface;
    return S_OK;
}
static ULONG WINAPI cf_AddRef(IClassFactory *iface) { return 2; }
static ULONG WINAPI cf_Release(IClassFactory *iface) { return 1; }
static HRESULT WINAPI cf_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID iid, void **out)
{
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    return IDispatch_QueryInterface(&object, iid, out);
}
static HRESULT WINAPI cf_LockServer(IClassFactory *iface, BOOL lock) { return S_OK; }
static IClassFactoryVtbl cf_vtbl = {cf_QueryInterface, cf_AddRef, cf_Release, cf_CreateInstance, cf_LockServer};
static IClassFactory factory = {&cf_vtbl};

static int server(void)
{
    DWORD cookie;
    MSG msg;

    main_thread = GetCurrentThreadId();
    SetTimer(NULL, 0, 20000, NULL);
    CoRegisterClassObject(&CLSID_Test, (IUnknown *)&factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &cookie);
    while (GetMessageW(&msg, NULL, 0, 0) > 0 && msg.message != WM_TIMER) DispatchMessageW(&msg);
    CoRevokeClassObject(cookie);
    CoUninitialize();
    return 0;
}

static void ok(BOOL good, const char *what, HRESULT hr)
{
    if (!good) failed = 1;
    printf("%s %s: %#lx\n", good ? "ok    " : "NOT OK", what, hr);
}

static void set_key(const WCHAR *name, const WCHAR *value)
{
    HKEY key;

    RegCreateKeyExW(root, name, 0, NULL, 0, KEY_WRITE, NULL, &key, NULL);
    RegSetValueExW(key, NULL, 0, REG_SZ, (const BYTE *)value, (wcslen(value) + 1) * sizeof(WCHAR));
    RegCloseKey(key);
}

int wmain(int argc, WCHAR **argv)
{
    WCHAR path[MAX_PATH], command[MAX_PATH + 20];
    IRunnableObject *runnable = NULL;
    IDispatch *disp = NULL;
    IOleObject *ole = NULL;
    IUnknown *unk = NULL, *unk2 = NULL;
    VARIANT arg, result;
    DISPPARAMS params = {&arg, NULL, 1, 0};
    HRESULT hr;

    setvbuf(stdout, NULL, _IONBF, 0);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (argc > 1 && wcsstr(argv[1], L"Embedding")) return server();

    if (GetProcAddress(GetModuleHandleW(L"ntdll"), "wine_get_version")) root = HKEY_LOCAL_MACHINE;
    GetModuleFileNameW(NULL, path, MAX_PATH);
    swprintf(command, ARRAYSIZE(command), L"\"%ls\"", path);
    set_key(KEY, L"swl test");
    set_key(KEY L"\\LocalServer32", command);
    set_key(KEY L"\\InprocHandler32", L"ole32.dll");

    hr = CoCreateInstance(&CLSID_Test, NULL, CLSCTX_ALL, &IID_IUnknown, (void **)&unk);
    ok(hr == S_OK, "CoCreateInstance", hr);
    if (unk)
    {
        hr = IUnknown_QueryInterface(unk, &IID_IRunnableObject, (void **)&runnable);
        ok(hr == S_OK, "it is a handler (IRunnableObject)", hr);
        if (runnable) printf("       running before: %d\n", IRunnableObject_IsRunning(runnable));
        hr = IUnknown_QueryInterface(unk, &IID_IDispatch, (void **)&disp);
        printf("       IDispatch before OleRun: %#lx\n", hr);
        if (disp) IDispatch_Release(disp);
        disp = NULL;

        hr = OleRun(unk);
        ok(hr == S_OK, "OleRun", hr);
        if (runnable) printf("       running after: %d\n", IRunnableObject_IsRunning(runnable));
        hr = IUnknown_QueryInterface(unk, &IID_IOleObject, (void **)&ole);
        printf("       IOleObject of the handler: %#lx\n", hr);
        if (ole)
        {
            CLSID clsid;
            DWORD status;
            SIZEL size;

            printf("       GetUserClassID %#lx", IOleObject_GetUserClassID(ole, &clsid));
            printf(", GetMiscStatus %#lx", IOleObject_GetMiscStatus(ole, DVASPECT_CONTENT, &status));
            printf(", GetExtent %#lx", IOleObject_GetExtent(ole, DVASPECT_CONTENT, &size));
            printf(", Update %#lx", IOleObject_Update(ole));
            printf(", DoVerb %#lx\n", IOleObject_DoVerb(ole, OLEIVERB_PRIMARY, NULL, NULL, 0, NULL, NULL));
            IOleObject_Release(ole);
        }
        hr = IUnknown_QueryInterface(unk, &IID_IDispatch, (void **)&disp);
        ok(hr == S_OK && disp, "IDispatch after OleRun", hr);
        if (disp)
        {
            IDispatch_QueryInterface(disp, &IID_IUnknown, (void **)&unk2);
            printf("       same identity: %d\n", unk == unk2);
            if (unk2) IUnknown_Release(unk2);
        }
        if (runnable) IRunnableObject_Release(runnable);
        IUnknown_Release(unk);
    }
    if (disp)
    {
        /* as MFC does it: the handler has been released, only IDispatch is left */
        V_VT(&arg) = VT_I4;
        V_I4(&arg) = 41;
        VariantInit(&result);
        hr = IDispatch_Invoke(disp, 7, &no_iid, 0, DISPATCH_METHOD, &params, &result, NULL, NULL);
        ok(hr == S_OK && V_VT(&result) == VT_I4 && V_I4(&result) == 42, "call the server", hr);
        IDispatch_Release(disp);
    }

    RegDeleteTreeW(root, KEY);
    CoUninitialize();
    return failed;
}
