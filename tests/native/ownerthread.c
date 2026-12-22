/*
 * ownerthread.exe: creating a window owned by a busy thread's window must not wait for that thread.
 *
 * SOLIDWORKS Simulation runs a study with its UI thread polling (Sleep) until meshing is done, while a
 * worker thread creates the mesh progress dialog owned by a hidden popup of the UI thread. Wine's X11
 * driver made the owner a managed window with a SetWindowPos sent to the owner's thread and waited
 * for it, so CreateWindowEx in the worker never returned: Run This Study hung SOLIDWORKS for good.
 * Windows doesn't need the owner's thread here.
 *
 * The main thread creates a hidden popup and then waits without processing messages; a second thread
 * creates a visible, captioned window owned by that popup. CreateWindowEx must return within 5 s.
 * Exit 0 if it does. Build: x86_64-w64-mingw32-gcc -O2 -o ownerthread.exe ownerthread.c -luser32
 */
#include <windows.h>
#include <stdio.h>

static HWND owner;
static HANDLE created;

static DWORD WINAPI worker(void *arg)
{
    MSG msg;
    HWND hwnd = CreateWindowExA(0, "static", "owned by a busy thread", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                200, 200, 300, 150, owner, 0, 0, 0);
    SetEvent(created);
    while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
    Sleep(200);
    DestroyWindow(hwnd);
    return 0;
}

int main(void)
{
    HANDLE thread;
    DWORD ret, end;
    MSG msg;

    owner = CreateWindowExA(0, "static", "ParentForProgressDialog", WS_POPUP, 0, 0, 4, 4, 0, 0, 0, 0);
    created = CreateEventA(NULL, TRUE, FALSE, NULL);
    thread = CreateThread(NULL, 0, worker, NULL, 0, NULL);

    /* busy: no message processing, like SOLIDWORKS' Sleep loop */
    ret = WaitForSingleObject(created, 5000);
    printf("%s: CreateWindowEx in the other thread %s\n", ret == WAIT_OBJECT_0 ? "ok" : "FAIL",
           ret == WAIT_OBJECT_0 ? "returned while this thread was busy" : "waited for this thread (deadlock)");

    /* let it finish either way */
    end = GetTickCount() + 10000;
    while (WaitForSingleObject(thread, 0) == WAIT_TIMEOUT && GetTickCount() < end)
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(10);
    }
    DestroyWindow(owner);
    return ret != WAIT_OBJECT_0;
}
