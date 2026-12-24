/* A program may register several class objects for the same class. COM hands out the newest one, and the one
 * before it when that is revoked. The welcome page of SOLIDWORKS Design Checker relies on it: MFC registers the
 * class of its documents and an automation object under the same id.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_class_twice.exe test_class_twice.c -lole32
 */
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <stdio.h>

static const GUID clsid = {0x5a1d0117, 0x2026, 0x4c24, {0xa1, 0x17, 0x53, 0x57, 0x4c, 0x00, 0x00, 0x01}};
static const GUID iid_unknown = {0x00000000, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
static const GUID iid_class_factory = {0x00000001, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
static int failed;

static HRESULT WINAPI factory_QueryInterface(IClassFactory *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualGUID(riid, &iid_unknown) && !IsEqualGUID(riid, &iid_class_factory)) return E_NOINTERFACE;
    *out = iface;
    return S_OK;
}

static ULONG WINAPI factory_AddRef(IClassFactory *iface) { return 2; }
static ULONG WINAPI factory_Release(IClassFactory *iface) { return 1; }
static HRESULT WINAPI factory_LockServer(IClassFactory *iface, BOOL lock) { return S_OK; }

static HRESULT WINAPI factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID riid, void **out)
{
    *out = NULL;
    return E_NOTIMPL;
}

static IClassFactoryVtbl vtbl = {factory_QueryInterface, factory_AddRef, factory_Release,
                                 factory_CreateInstance, factory_LockServer};
static IClassFactory first = {&vtbl}, second = {&vtbl};

static void check(const char *when, IClassFactory *expected)
{
    IClassFactory *factory = NULL;

    CoGetClassObject(&clsid, CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER, NULL, &iid_class_factory, (void **)&factory);
    printf("%s %s: %s\n", factory == expected ? "ok    " : "NOT OK", when,
           factory == &first ? "the first" : factory == &second ? "the second" : "none");
    if (factory != expected) failed = 1;
}

int main(void)
{
    static const DWORD flags[] = {REGCLS_MULTIPLEUSE, REGCLS_MULTI_SEPARATE};
    DWORD cookie1, cookie2;
    HRESULT hr1, hr2;
    int i, order;

    CoInitialize(NULL);
    for (i = 0; i < 2; i++) for (order = 0; order < 2; order++)
    {
        printf("       %s\n", i ? "REGCLS_MULTI_SEPARATE" : "REGCLS_MULTIPLEUSE");
        cookie1 = cookie2 = 0;
        hr1 = CoRegisterClassObject(&clsid, (IUnknown *)&first, CLSCTX_LOCAL_SERVER, flags[i], &cookie1);
        check("one registered", &first);
        hr2 = CoRegisterClassObject(&clsid, (IUnknown *)&second, CLSCTX_LOCAL_SERVER, flags[i], &cookie2);
        if (hr1 || hr2 || !cookie1 || !cookie2 || cookie1 == cookie2)
        {
            printf("NOT OK registered: %08lx %08lx\n", hr1, hr2);
            failed = 1;
        }
        check("two registered", &second);
        CoRevokeClassObject(order ? cookie1 : cookie2);
        check(order ? "the first revoked" : "the second revoked", order ? &second : &first);
        CoRevokeClassObject(order ? cookie2 : cookie1);
        check("both revoked", NULL);
    }
    CoUninitialize();
    return failed;
}
