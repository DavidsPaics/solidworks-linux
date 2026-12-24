/*
 * wmithread.exe: WMI objects can be passed to another thread.
 *
 * .NET connects to WMI in a thread of its own and then uses the objects in the thread of the program. In Wine
 * they couldn't be passed on, so a WMI query from a window thread failed with "Specified cast is not valid."
 * if other threads used COM as well. The 3DEXPERIENCE connector makes such a query when its sign-in has
 * expired (issue 157).
 *
 * The test connects in one thread, passes the services object to a single-threaded apartment and runs a query
 * there, then passes one result back. It does the same with a proxy, as .NET needs it. Exit 0 if all of this
 * works. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o wmithread.exe wmithread.c -lole32 -loleaut32 -lwbemuuid -luuid
 */
#define COBJMACROS
#include <stdio.h>
#include <windows.h>
#include <wbemcli.h>

static IStream *stream, *proxy_stream;
static int failures;
#define CHECK(hr, what) do { HRESULT h_ = (hr); printf( "%-45s %#lx\n", what, h_ ); if (FAILED(h_)) failures++; } while (0)

static HANDLE connected, finished;

static DWORD CALLBACK connect_thread( void *arg )
{
    IWbemLocator *locator = NULL;
    IWbemServices *services = NULL;
    IWbemClassObject *object = NULL;
    BSTR path = SysAllocString( L"ROOT\\CIMV2" );
    VARIANT name;

    CoInitializeEx( NULL, COINIT_MULTITHREADED );
    CHECK( CoCreateInstance( &CLSID_WbemLocator, NULL, CLSCTX_INPROC_SERVER, &IID_IWbemLocator, (void **)&locator ), "create the locator" );
    if (locator) CHECK( IWbemLocator_ConnectServer( locator, path, NULL, NULL, NULL, 0, NULL, NULL, &services ), "connect" );
    if (services) CHECK( CoMarshalInterThreadInterfaceInStream( &IID_IWbemServices, (IUnknown *)services, &stream ), "pass on the services" );
    if (services)
    {
        /* .NET puts a wrapper around the services, which needs a proxy. Do without the object's own way here. */
        IMarshal *marshal = NULL;
        LARGE_INTEGER zero = {{ 0 }};
        CHECK( CreateStreamOnHGlobal( NULL, TRUE, &proxy_stream ), "create a stream" );
        CHECK( CoGetStandardMarshal( &IID_IWbemServices, (IUnknown *)services, MSHCTX_INPROC, NULL, MSHLFLAGS_NORMAL, &marshal ), "standard marshaller" );
        if (marshal) CHECK( IMarshal_MarshalInterface( marshal, proxy_stream, &IID_IWbemServices, services, MSHCTX_INPROC, NULL, MSHLFLAGS_NORMAL ), "pass on the services with a proxy" );
        IStream_Seek( proxy_stream, zero, STREAM_SEEK_SET, NULL );
        if (marshal) IMarshal_Release( marshal );
    }
    SetEvent( connected );
    WaitForSingleObject( finished, INFINITE );

    if (stream) CHECK( CoGetInterfaceAndReleaseStream( stream, &IID_IWbemClassObject, (void **)&object ), "receive a result" );
    if (object)
    {
        VariantInit( &name );
        CHECK( IWbemClassObject_Get( object, L"Name", 0, &name, NULL, NULL ), "read its name" );
        if (V_VT( &name ) == VT_BSTR) printf( "process: %ls\n", V_BSTR( &name ) );
        VariantClear( &name );
        IWbemClassObject_Release( object );
    }
    else failures++;
    if (services) IWbemServices_Release( services );
    if (locator) IWbemLocator_Release( locator );
    SysFreeString( path );
    CoUninitialize();
    return 0;
}

int main(void)
{
    IWbemServices *services = NULL;
    IEnumWbemClassObject *list = NULL;
    IWbemClassObject *object = NULL;
    BSTR wql = SysAllocString( L"WQL" ), query = SysAllocString( L"SELECT * FROM Win32_Process" );
    HANDLE thread;
    ULONG count = 0;

    CoInitializeEx( NULL, COINIT_APARTMENTTHREADED );
    connected = CreateEventA( NULL, FALSE, FALSE, NULL );
    finished = CreateEventA( NULL, FALSE, FALSE, NULL );
    thread = CreateThread( NULL, 0, connect_thread, NULL, 0, NULL );
    WaitForSingleObject( connected, INFINITE );

    if (stream) CHECK( CoGetInterfaceAndReleaseStream( stream, &IID_IWbemServices, (void **)&services ), "receive the services" );
    stream = NULL;
    if (services)
    {
        CHECK( IWbemServices_ExecQuery( services, wql, query, WBEM_FLAG_RETURN_IMMEDIATELY | WBEM_FLAG_FORWARD_ONLY, NULL, &list ), "query" );
        if (list) CHECK( IEnumWbemClassObject_Next( list, WBEM_INFINITE, 1, &object, &count ), "get a result" );
        if (object) CHECK( CoMarshalInterThreadInterfaceInStream( &IID_IWbemClassObject, (IUnknown *)object, &stream ), "pass on the result" );
    }
    else failures++;
    if (proxy_stream)
    {
        IWbemServices *proxy = NULL;
        IEnumWbemClassObject *proxy_list = NULL;
        IWbemClassObject *proxy_object = NULL;
        CHECK( CoUnmarshalInterface( proxy_stream, &IID_IWbemServices, (void **)&proxy ), "receive the services as a proxy" );
        if (proxy) CHECK( IWbemServices_ExecQuery( proxy, wql, query, WBEM_FLAG_RETURN_IMMEDIATELY | WBEM_FLAG_FORWARD_ONLY, NULL, &proxy_list ), "query with the proxy" );
        if (proxy_list) CHECK( CoSetProxyBlanket( (IUnknown *)proxy_list, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL, RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE ), "set the security of the results" );
        if (proxy_list) CHECK( IEnumWbemClassObject_Next( proxy_list, WBEM_INFINITE, 1, &proxy_object, &count ), "get a result with the proxy" );
        if (!proxy_object) failures++;
        if (proxy_object) IWbemClassObject_Release( proxy_object );
        if (proxy_list) IEnumWbemClassObject_Release( proxy_list );
        if (proxy) IWbemServices_Release( proxy );
        IStream_Release( proxy_stream );
    }
    SetEvent( finished );
    WaitForSingleObject( thread, 10000 );

    if (object) IWbemClassObject_Release( object );
    if (list) IEnumWbemClassObject_Release( list );
    if (services) IWbemServices_Release( services );
    SysFreeString( wql );
    SysFreeString( query );
    CoUninitialize();
    printf( "%d failures\n", failures );
    return failures != 0;
}
