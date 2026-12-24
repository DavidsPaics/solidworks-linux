/* How long does it take to create an object of a COM program that has to be started first?
 *
 * Registers itself as such a program for a class of its own, which takes 150 ms to get ready. Wine looked only once
 * per second whether it is (patch 0129). Works on Windows as well.
 *
 * x86_64-w64-mingw32-gcc -municode -O2 -o test_local_server.exe test_local_server.c -lole32 -luuid
 */
#define COBJMACROS
#include <windows.h>
#include <stdio.h>

#define READY_AFTER 150

static const CLSID clsid = {0x5e1f3a07, 0x7c5b, 0x4d0e, {0x9a, 0x41, 0x2f, 0x6b, 0x10, 0x83, 0xc4, 0x55}};
static const WCHAR class_key[] = L"Software\\Classes\\CLSID\\{5E1F3A07-7C5B-4D0E-9A41-2F6B1083C455}";
static int failures;
static DWORD main_thread;

static void check(const char *what, BOOL ok)
{
    printf("%s %s\n", ok ? "ok    " : "NOT OK", what);
    if (!ok) failures++;
}

/* an object without functions of its own; the server ends when it is released */
static HRESULT WINAPI object_QueryInterface(IUnknown *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualGUID(iid, &IID_IUnknown)) return E_NOINTERFACE;
    *out = iface;
    IUnknown_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI object_AddRef(IUnknown *iface)
{
    return CoAddRefServerProcess();
}

static ULONG WINAPI object_Release(IUnknown *iface)
{
    ULONG ref = CoReleaseServerProcess();

    if (!ref) PostThreadMessageW(main_thread, WM_QUIT, 0, 0);
    return ref;
}

static const IUnknownVtbl object_vtbl = {object_QueryInterface, object_AddRef, object_Release};
static IUnknown object = {(IUnknownVtbl *)&object_vtbl};

static HRESULT WINAPI factory_QueryInterface(IClassFactory *iface, REFIID iid, void **out)
{
    *out = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IClassFactory) ? iface : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI factory_AddRef(IClassFactory *iface)
{
    return 2;
}

static ULONG WINAPI factory_Release(IClassFactory *iface)
{
    return 1;
}

static HRESULT WINAPI factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID iid, void **out)
{
    return outer ? CLASS_E_NOAGGREGATION : IUnknown_QueryInterface(&object, iid, out);
}

static HRESULT WINAPI factory_LockServer(IClassFactory *iface, BOOL lock)
{
    return S_OK;
}

static const IClassFactoryVtbl factory_vtbl =
{
    factory_QueryInterface, factory_AddRef, factory_Release, factory_CreateInstance, factory_LockServer
};
static IClassFactory factory = {(IClassFactoryVtbl *)&factory_vtbl};

static int server(void)
{
    DWORD cookie;
    MSG msg;

    main_thread = GetCurrentThreadId();
    Sleep(READY_AFTER);
    CoRegisterClassObject(&clsid, (IUnknown *)&factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &cookie);
    SetTimer(NULL, 0, 20000, NULL);  /* in case that nobody comes */
    while (GetMessageW(&msg, NULL, 0, 0) > 0 && msg.message != WM_TIMER) DispatchMessageW(&msg);
    CoRevokeClassObject(cookie);
    CoUninitialize();
    return 0;
}

static DWORD create(HRESULT *hr)
{
    DWORD start = GetTickCount();
    IUnknown *unk = NULL;

    *hr = CoCreateInstance(&clsid, NULL, CLSCTX_LOCAL_SERVER, &IID_IUnknown, (void **)&unk);
    start = GetTickCount() - start;
    if (unk) IUnknown_Release(unk);
    return start;
}

int wmain(int argc, WCHAR **argv)
{
    BOOL wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != NULL;
    HKEY root = wine ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, key;
    WCHAR command[MAX_PATH + 2];
    HRESULT hr;
    DWORD time;
    int i;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (argc > 1) return server();

    command[0] = '"';
    GetModuleFileNameW(NULL, command + 1, MAX_PATH);
    lstrcatW(command, L"\"");
    if (RegCreateKeyExW(root, class_key, 0, NULL, 0, KEY_WRITE, NULL, &key, NULL)) return printf("NOT OK could not register\n"), 1;
    RegSetKeyValueW(key, L"LocalServer32", NULL, REG_SZ, command, (lstrlenW(command) + 1) * sizeof(WCHAR));
    RegCloseKey(key);

    for (i = 0; i < 3; i++)
    {
        time = create(&hr);
        printf("       %lu ms\n", time);
        check("object created", hr == S_OK);
        check("less than 700 ms", time < 700);
        Sleep(500);  /* the program ends */
    }

    /* a program that ends at once */
    RegCreateKeyExW(root, class_key, 0, NULL, 0, KEY_WRITE, NULL, &key, NULL);
    RegSetKeyValueW(key, L"LocalServer32", NULL, REG_SZ, L"cmd.exe /c exit", 32);
    RegCloseKey(key);
    if (wine)
    {
        time = create(&hr);
        printf("       %lu ms, %#lx\n", time, hr);
        check("a program that ends at once is noticed (Wine)", FAILED(hr) && time < 2000);
    }

    RegDeleteTreeW(root, class_key);
    CoUninitialize();
    return failures != 0;
}
