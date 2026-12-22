/*
 * comstale.exe: a COM server that ends without revoking its classes must not block a new server.
 *
 * After SOLIDWORKS crashed (or the launcher ended a stuck session), CreateObject("SldWorks.Application")
 * failed for the next SOLIDWORKS ("ActiveX component can't create object"): Wine's rpcss kept the class
 * object registered by the dead process, gave it out first, and the call to it failed with
 * RPC_S_SERVER_UNAVAILABLE. Windows drops the classes of a server that has ended.
 *
 * The test starts a server that registers a class and terminates itself without revoking it, then a
 * second server that registers the same class, and gets the class object: it must come from the
 * second server. Exit 0 if all checks pass.
 * Build: x86_64-w64-mingw32-gcc -O2 -o comstale.exe comstale.c -lole32 -luuid
 */
#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <stdio.h>

/* random, used only by this test */
static const CLSID clsid_test = {0x5c0d6b2e, 0x8f43, 0x4c41, {0x9a, 0x6e, 0x1d, 0x2f, 0x3b, 0x77, 0x51, 0xc4}};
static const WCHAR stop_event_name[] = L"swl_comstale_stop";
static int failures;
static LONG calls;

static HRESULT WINAPI cf_QueryInterface(IClassFactory *iface, REFIID riid, void **obj)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory)) { *obj = iface; return S_OK; }
    *obj = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI cf_AddRef(IClassFactory *iface) { return 2; }
static ULONG WINAPI cf_Release(IClassFactory *iface) { return 1; }
static HRESULT WINAPI cf_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID riid, void **obj)
{
    /* the client calls this to find out which server answered: the count tells */
    InterlockedIncrement(&calls);
    *obj = NULL;
    return CLASS_E_CLASSNOTAVAILABLE;
}
static HRESULT WINAPI cf_LockServer(IClassFactory *iface, BOOL lock)
{
    return S_OK;
}
static IClassFactoryVtbl cf_vtbl = {cf_QueryInterface, cf_AddRef, cf_Release, cf_CreateInstance, cf_LockServer};
static IClassFactory factory = {&cf_vtbl};

static int server(const char *mode, const char *ready_name)
{
    HANDLE ready = OpenEventA(EVENT_MODIFY_STATE, FALSE, ready_name);
    HANDLE stop = CreateEventW(NULL, TRUE, FALSE, stop_event_name);
    DWORD cookie;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoRegisterClassObject(&clsid_test, (IUnknown *)&factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &cookie);
    printf("  server %s (process %lu): CoRegisterClassObject %08lx\n", mode, GetCurrentProcessId(), hr);
    fflush(stdout);
    SetEvent(ready);
    if (!strcmp(mode, "crash")) TerminateProcess(GetCurrentProcess(), 3); /* no CoRevokeClassObject */
    WaitForSingleObject(stop, 60000);
    printf("  server %s: CreateInstance calls seen: %ld\n", mode, calls);
    CoRevokeClassObject(cookie);
    CoUninitialize();
    return calls > 0 ? 0 : 1;
}

static HANDLE start_server(const char *mode)
{
    char cmd[2 * MAX_PATH], self[MAX_PATH], ready_name[64];
    STARTUPINFOA si = {sizeof si};
    PROCESS_INFORMATION pi;
    HANDLE ready;

    snprintf(ready_name, sizeof ready_name, "swl_comstale_ready_%s", mode);
    ready = CreateEventA(NULL, TRUE, FALSE, ready_name);
    GetModuleFileNameA(NULL, self, sizeof self);
    snprintf(cmd, sizeof cmd, "\"%s\" server %s %s", self, mode, ready_name);
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return NULL;
    WaitForSingleObject(ready, 20000);
    CloseHandle(ready);
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

int main(int argc, char **argv)
{
    HANDLE crashed, live, stop;
    IClassFactory *cf = NULL;
    DWORD code = 99;
    HRESULT hr;

    if (argc == 4 && !strcmp(argv[1], "server")) return server(argv[2], argv[3]);

    stop = CreateEventW(NULL, TRUE, FALSE, stop_event_name);
    crashed = start_server("crash");
    WaitForSingleObject(crashed, 20000);
    GetExitCodeProcess(crashed, &code);
    printf("first server ended with %lu without revoking its class\n", code);
    live = start_server("live");

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoGetClassObject(&clsid_test, CLSCTX_LOCAL_SERVER, NULL, &IID_IClassFactory, (void **)&cf);
    printf("%s: CoGetClassObject %08lx (wanted S_OK from the second server)\n", hr == S_OK ? "ok" : "FAIL", hr);
    if (hr != S_OK) failures++;
    if (cf)
    {
        IUnknown *unk = NULL;
        hr = IClassFactory_CreateInstance(cf, NULL, &IID_IUnknown, (void **)&unk);
        printf("%s: CreateInstance through the class object %08lx (the test server answers CLASS_E_CLASSNOTAVAILABLE)\n",
               hr == CLASS_E_CLASSNOTAVAILABLE ? "ok" : "FAIL", hr);
        if (hr != CLASS_E_CLASSNOTAVAILABLE) failures++;
        IClassFactory_Release(cf);
    }
    CoUninitialize();

    SetEvent(stop);
    WaitForSingleObject(live, 20000);
    GetExitCodeProcess(live, &code);
    printf("%s: the second server answered (exit %lu)\n", code == 0 ? "ok" : "FAIL", code);
    if (code != 0) failures++;
    printf("%d failures\n", failures);
    return failures != 0;
}
