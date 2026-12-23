/*
 * comdetach.exe: a thread that ends without CoUninitialize must not wait for another thread.
 *
 * SOLIDWORKS' "Load Model Thread" ends while it still holds objects of the main thread. Wine released them
 * with a call to the main thread while it held the loader lock. If the main thread needed that lock at the
 * same moment, for example to run a window hook, SOLIDWORKS froze for good.
 * Here the main thread asks for the loader lock while the other thread ends. The references must still be
 * released afterwards.
 * Exit 0 = passed. A deadlock ends the test after 15 seconds with exit code 3.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o comdetach.exe comdetach.c -lole32 -luuid -luser32
 */
#define COBJMACROS
#include <stdio.h>
#include <windows.h>

static LONG refs = 1;
static HRESULT WINAPI unk_QueryInterface(IUnknown *iface, REFIID iid, void **out)
{
    if (!IsEqualIID(iid, &IID_IUnknown)) { *out = NULL; return E_NOINTERFACE; }
    *out = iface; InterlockedIncrement(&refs); return S_OK;
}
static ULONG WINAPI unk_AddRef(IUnknown *iface) { return InterlockedIncrement(&refs); }
static ULONG WINAPI unk_Release(IUnknown *iface) { return InterlockedDecrement(&refs); }
static IUnknownVtbl vtbl = { unk_QueryInterface, unk_AddRef, unk_Release };
static IUnknown object = { &vtbl };

static IStream *stream;
static HANDLE ready;
static DWORD model;

static DWORD WINAPI load_thread(void *arg)
{
    IUnknown *proxy = NULL;
    HRESULT hr = CoInitializeEx(NULL, model);
    if (SUCCEEDED(hr)) hr = CoGetInterfaceAndReleaseStream(stream, &IID_IUnknown, (void **)&proxy);
    if (FAILED(hr) || !proxy) printf("unmarshal: %#lx\n", (unsigned long)hr);
    SetEvent(ready);
    return 0;                       /* neither Release nor CoUninitialize */
}

static DWORD WINAPI watchdog(void *arg)
{
    Sleep(15000);
    printf("FAILED: the main thread waits for the loader lock and never gets it\n");
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 3);
    return 0;
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms; MSG msg;
    while ((int)(end - GetTickCount()) > 0)
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
        while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
}

int main(void)
{
    static const DWORD models[] = { COINIT_APARTMENTTHREADED, COINIT_MULTITHREADED };
    int i, r, bad = 0;

    CreateThread(NULL, 0, watchdog, NULL, 0, NULL);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    for (r = 0; r < 6; r++)
    {
        HMODULE module;
        HANDLE thread;
        HRESULT hr;

        model = models[r % 2];
        hr = CoMarshalInterThreadInterfaceInStream(&IID_IUnknown, &object, &stream);
        if (FAILED(hr)) { printf("marshal: %#lx\n", (unsigned long)hr); return 1; }
        thread = CreateThread(NULL, 0, load_thread, NULL, 0, NULL);
        /* unmarshaling calls this thread */
        while (MsgWaitForMultipleObjects(1, &ready, FALSE, INFINITE, QS_ALLINPUT) == 1)
        {
            MSG msg;
            while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        }
        Sleep(100);                 /* the other thread is ending now */
        for (i = 0; i < 20; i++)
        {
            GetModuleHandleExW(0, L"kernel32.dll", &module);   /* takes the loader lock */
            FreeLibrary(module);
        }
        if (WaitForSingleObject(thread, 5000)) { printf("round %d: the thread did not end\n", r); bad++; }
        CloseHandle(thread);
        for (i = 0; i < 50 && refs != 1; i++) pump(20);
        if (refs != 1) { printf("round %d: %ld references are left\n", r, (long)refs - 1); bad++; refs = 1; }
    }
    CoUninitialize();
    printf(bad ? "FAILED\n" : "ok\n");
    return bad ? 1 : 0;
}
