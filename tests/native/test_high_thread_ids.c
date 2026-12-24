/* COM objects of threads with an id above 65535, and objects that are gone.
 *
 * Ids get this high when many programs have run, or while something keeps handles of ended threads. The test does
 * the latter. It opens no window and ends after a few seconds.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_high_thread_ids.exe test_high_thread_ids.c -lole32 -luuid
 */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static IStream *stream;
static HANDLE ready, finish;
static int failed;

static HRESULT WINAPI object_QueryInterface(IPersist *iface, REFIID iid, void **out)
{
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IPersist))
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    *out = iface;
    return S_OK;
}
static ULONG WINAPI object_AddRef(IPersist *iface) { return 2; }
static ULONG WINAPI object_Release(IPersist *iface) { return 1; }
static HRESULT WINAPI object_GetClassID(IPersist *iface, CLSID *clsid)
{
    *clsid = IID_IPersist;
    return S_OK;
}
static IPersistVtbl vtbl = {object_QueryInterface, object_AddRef, object_Release, object_GetClassID};
static IPersist object = {&vtbl};

static void ok(BOOL good, const char *what, HRESULT hr)
{
    if (!good) failed = 1;
    printf("%s %s: %#lx\n", good ? "ok    " : "NOT OK", what, hr);
}

/* an apartment with an object; flags say how it is handed over */
static DWORD WINAPI server(void *flags)
{
    HRESULT hr;
    DWORD index;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    CreateStreamOnHGlobal(NULL, TRUE, &stream);
    hr = CoMarshalInterface(stream, &IID_IPersist, (IUnknown *)&object, MSHCTX_INPROC, NULL, (DWORD)(DWORD_PTR)flags);
    if (FAILED(hr)) ok(FALSE, "CoMarshalInterface", hr);
    SetEvent(ready);
    CoWaitForMultipleHandles(0, INFINITE, 1, &finish, &index);
    CoUninitialize();
    return 0;
}

static BOOL serve;

static DWORD WINAPI maybe_server(void *flags)
{
    return serve ? server(flags) : 0;
}

static void check(const char *name, HANDLE thread)
{
    static const LARGE_INTEGER zero;
    IPersist *persist = NULL;
    char what[100];
    HRESULT hr;

    ResumeThread(thread);
    WaitForSingleObject(ready, INFINITE);
    IStream_Seek(stream, zero, STREAM_SEEK_SET, NULL);
    hr = CoUnmarshalInterface(stream, &IID_IPersist, (void **)&persist);
    snprintf(what, sizeof(what), "%s, get it", name);
    ok(hr == S_OK && persist, what, hr);
    if (hr == S_OK && persist)
    {
        CLSID clsid = {0};

        hr = IPersist_GetClassID(persist, &clsid);
        snprintf(what, sizeof(what), "%s, call it", name);
        ok(hr == S_OK && IsEqualGUID(&clsid, &IID_IPersist), what, hr);
        IPersist_Release(persist);
    }
    SetEvent(finish);
    WaitForSingleObject(thread, INFINITE);

    /* the apartment and its object are gone now */
    persist = NULL;
    IStream_Seek(stream, zero, STREAM_SEEK_SET, NULL);
    hr = CoUnmarshalInterface(stream, &IID_IPersist, (void **)&persist);
    snprintf(what, sizeof(what), "%s, get it after its thread has ended", name);
    ok(FAILED(hr) == !persist, what, hr);
    CloseHandle(thread);
}

/* the other process: hands over an object and disconnects it */
static int other_process(HANDLE pipe, HANDLE done)
{
    HGLOBAL memory;
    DWORD written;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    CreateStreamOnHGlobal(NULL, TRUE, &stream);
    hr = CoMarshalInterface(stream, &IID_IPersist, (IUnknown *)&object, MSHCTX_LOCAL, NULL, MSHLFLAGS_TABLEWEAK);
    if (FAILED(hr)) ok(FALSE, "CoMarshalInterface", hr);
    CoDisconnectObject((IUnknown *)&object, 0);
    GetHGlobalFromStream(stream, &memory);
    WriteFile(pipe, GlobalLock(memory), GlobalSize(memory), &written, NULL);
    WaitForSingleObject(done, 20000);
    CoUninitialize();
    return 0;
}

/* a result that means success must come with an object */
static void check_disconnected(void)
{
    static const LARGE_INTEGER zero;
    SECURITY_ATTRIBUTES inherit = {sizeof(inherit), NULL, TRUE};
    STARTUPINFOW startup = {sizeof(startup)};
    HANDLE done = CreateEventW(&inherit, TRUE, FALSE, NULL), pipe_read, pipe_write;
    WCHAR command[MAX_PATH + 60], path[MAX_PATH];
    IPersist *persist = NULL;
    PROCESS_INFORMATION info;
    char data[4096];
    DWORD size = 0;
    HRESULT hr;

    CreatePipe(&pipe_read, &pipe_write, &inherit, 0);
    GetModuleFileNameW(NULL, path, MAX_PATH);
    swprintf(command, ARRAYSIZE(command), L"\"%ls\" %Iu %Iu", path, (DWORD_PTR)pipe_write, (DWORD_PTR)done);
    if (!CreateProcessW(path, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &info))
    {
        ok(FALSE, "CreateProcess", GetLastError());
        return;
    }
    CloseHandle(pipe_write);
    ReadFile(pipe_read, data, sizeof(data), &size, NULL);
    CreateStreamOnHGlobal(NULL, TRUE, &stream);
    IStream_Write(stream, data, size, NULL);
    IStream_Seek(stream, zero, STREAM_SEEK_SET, NULL);
    hr = CoUnmarshalInterface(stream, &IID_IPersist, (void **)&persist);
    ok(FAILED(hr) == !persist, "disconnected object of another process, get it", hr);
    IStream_Release(stream);
    SetEvent(done);
    WaitForSingleObject(info.hProcess, INFINITE);
    CloseHandle(info.hProcess);
    CloseHandle(info.hThread);
    CloseHandle(pipe_read);
    CloseHandle(done);
}

int main(int argc, char **argv)
{
    static HANDLE handles[40000];
    HANDLE strong = NULL, normal = NULL;
    DWORD id = 0, id2 = 0;
    int i, count;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 3) return other_process((HANDLE)strtoull(argv[1], NULL, 10), (HANDLE)strtoull(argv[2], NULL, 10));
    ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    finish = CreateEventW(NULL, FALSE, FALSE, NULL);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    normal = CreateThread(NULL, 0, server, (void *)MSHLFLAGS_NORMAL, CREATE_SUSPENDED, &id);
    printf("thread id %#lx\n", id);
    check("object of a thread", normal);
    check_disconnected();

    /* ids stay in use while there are handles */
    for (count = 0; count < 39998 && (id <= 0xffff || id2 <= 0xffff); )
    {
        normal = CreateThread(NULL, 0, maybe_server, (void *)MSHLFLAGS_NORMAL, CREATE_SUSPENDED, &id);
        if (id == 0x10000)
        {
            for (i = count & ~63; i < count; i++) WaitForSingleObject(handles[i], INFINITE);
            serve = TRUE;
            check("object of thread 0x10000", normal);
            serve = FALSE;
            continue;
        }
        strong = CreateThread(NULL, 0, maybe_server, (void *)MSHLFLAGS_TABLESTRONG, CREATE_SUSPENDED, &id2);
        if (id > 0xffff && id2 > 0xffff) break;
        ResumeThread(normal);
        ResumeThread(strong);
        handles[count++] = normal;
        handles[count++] = strong;
        if (!(count % 64)) WaitForMultipleObjects(64, &handles[count - 64], TRUE, INFINITE);
    }
    printf("thread ids %#lx and %#lx after %d other threads\n", id, id2, count);
    if (id <= 0xffff || id2 <= 0xffff) { printf("skipped, no high ids\n"); return failed; }
    for (i = count & ~63; i < count; i++) WaitForSingleObject(handles[i], INFINITE);
    serve = TRUE;
    check("object of a thread with a high id", normal);
    check("table object of a thread with a high id", strong);

    for (i = 0; i < count; i++) CloseHandle(handles[i]);
    CoUninitialize();
    return failed;
}
