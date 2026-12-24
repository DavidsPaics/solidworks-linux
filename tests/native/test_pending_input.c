/* Keys and clicks that wait in the input queue must survive changes to attached threads. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum change
{
    OTHER_THREAD_ENDS,
    OTHER_THREAD_DETACHES,
    MAIN_THREAD_DETACHES,
    MIDDLE_THREAD_ENDS,
    THREADS_ATTACH,
    CHILD_WINDOW_DESTROYED,
    CHILD_THREAD_ENDS,
};

static const char *names[] =
{
    "attached thread ends",
    "attached thread detaches",
    "main thread detaches",
    "thread between two others ends",
    "threads are attached",
    "child window is destroyed",
    "thread with child window ends",
};

struct worker
{
    enum change change;
    HANDLE ready, go, done, quit;
};

static HWND window;
static DWORD main_thread;
static char keys[16];
static int clicks;

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    size_t len = strlen(keys);

    if (msg == WM_KEYDOWN && len < sizeof(keys) - 1)
    {
        keys[len] = (char)wparam;
        keys[len + 1] = 0;
    }
    if (msg == WM_LBUTTONDOWN) clicks++;
    if (msg == WM_SETCURSOR) return TRUE;
    return DefWindowProcA(hwnd, msg, wparam, lparam);
}

static void pump(DWORD ms)
{
    DWORD start = GetTickCount();
    MSG msg;

    do
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(5);
    } while (GetTickCount() - start < ms);
}

/* wait without reading hardware input: only sent messages are handled */
static void wait_sent(HANDLE handle)
{
    DWORD start = GetTickCount();
    MSG msg;

    while (GetTickCount() - start < 3000 &&
           MsgWaitForMultipleObjects(1, &handle, FALSE, 100, QS_SENDMESSAGE) != WAIT_OBJECT_0)
        PeekMessageA(&msg, 0, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
}

static DWORD WINAPI worker_thread(void *arg)
{
    struct worker *worker = arg;
    DWORD self = GetCurrentThreadId();
    HWND child = 0;
    MSG msg;

    PeekMessageA(&msg, 0, 0, 0, PM_NOREMOVE);
    if (worker->change == CHILD_WINDOW_DESTROYED || worker->change == CHILD_THREAD_ENDS)
        child = CreateWindowExA(0, "static", "child", WS_CHILD | WS_VISIBLE, 120, 5, 50, 20, window, 0, 0, NULL);
    else if (worker->change == MAIN_THREAD_DETACHES)
        AttachThreadInput(main_thread, self, TRUE);
    else if (worker->change != THREADS_ATTACH)
        AttachThreadInput(self, main_thread, TRUE);
    SetEvent(worker->ready);

    while (MsgWaitForMultipleObjects(1, &worker->go, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);

    if (worker->change == OTHER_THREAD_DETACHES) AttachThreadInput(self, main_thread, FALSE);
    if (worker->change == MAIN_THREAD_DETACHES) AttachThreadInput(main_thread, self, FALSE);
    if (worker->change == THREADS_ATTACH) AttachThreadInput(main_thread, self, TRUE);
    if (worker->change == CHILD_WINDOW_DESTROYED) DestroyWindow(child);
    if (worker->change != OTHER_THREAD_ENDS && worker->change != MIDDLE_THREAD_ENDS &&
        worker->change != CHILD_THREAD_ENDS)
    {
        SetEvent(worker->done);
        WaitForSingleObject(worker->quit, 5000);
    }
    return 0;
}

/* third thread in a chain, attached to the worker only */
static DWORD WINAPI end_thread(void *arg)
{
    HANDLE *events = arg;
    MSG msg;

    PeekMessageA(&msg, 0, 0, 0, PM_NOREMOVE);
    SetEvent(events[0]);
    while (MsgWaitForMultipleObjects(1, &events[1], FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
    return 0;
}

static void press(WORD key)
{
    INPUT input[2] = {{0}};

    input[0].type = input[1].type = INPUT_KEYBOARD;
    input[0].ki.wVk = input[1].ki.wVk = key;
    input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, input, sizeof(*input));
}

static void click(void)
{
    INPUT input[2] = {{0}};

    input[0].type = input[1].type = INPUT_MOUSE;
    input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(2, input, sizeof(*input));
}

static int run(enum change change)
{
    HCURSOR cross = LoadCursorA(0, (const char *)IDC_CROSS), cursor;
    struct worker worker = {0};
    HANDLE thread, chain = 0, events[2];
    int keep_cursor = change != MAIN_THREAD_DETACHES && change != THREADS_ATTACH, good;
    DWORD id, chain_id;

    worker.change = change;
    worker.ready = CreateEventA(NULL, FALSE, FALSE, NULL);
    worker.go = CreateEventA(NULL, TRUE, FALSE, NULL);
    worker.done = CreateEventA(NULL, FALSE, FALSE, NULL);
    worker.quit = CreateEventA(NULL, TRUE, FALSE, NULL);
    events[0] = CreateEventA(NULL, FALSE, FALSE, NULL);
    events[1] = CreateEventA(NULL, TRUE, FALSE, NULL);

    window = CreateWindowExA(WS_EX_TOPMOST, "pending input", "pending input", WS_POPUP | WS_BORDER | WS_VISIBLE,
                             100, 100, 200, 120, 0, 0, 0, NULL);
    SetForegroundWindow(window);
    SetFocus(window);
    SetCursorPos(150, 180);
    pump(200);

    thread = CreateThread(NULL, 0, worker_thread, &worker, 0, &id);
    wait_sent(worker.ready);
    if (change == MIDDLE_THREAD_ENDS)
    {
        chain = CreateThread(NULL, 0, end_thread, events, 0, &chain_id);
        wait_sent(events[0]);
        AttachThreadInput(chain_id, id, TRUE);
    }
    if (GetForegroundWindow() != window) SetForegroundWindow(window);
    pump(100);
    SetCursor(cross);
    keys[0] = 0;
    clicks = 0;

    /* this input waits while the threads change */
    press('A');
    click();
    press('B');
    Sleep(50);
    SetEvent(worker.go);
    wait_sent(change == OTHER_THREAD_ENDS || change == MIDDLE_THREAD_ENDS || change == CHILD_THREAD_ENDS ?
              thread : worker.done);
    Sleep(50);
    cursor = GetCursor();
    pump(200);
    press('C');
    pump(100);

    good = !strcmp(keys, "ABC") && clicks == 1 && (!keep_cursor || cursor == cross);
    printf("%s: %-30s keys %-3s, clicks %d, pointer %s\n", good ? "ok  " : "FAIL", names[change], keys, clicks,
           cursor == cross ? "kept" : "changed");

    SetEvent(worker.quit);
    SetEvent(events[1]);
    WaitForSingleObject(thread, 3000);
    CloseHandle(thread);
    if (chain)
    {
        WaitForSingleObject(chain, 3000);
        CloseHandle(chain);
    }
    CloseHandle(worker.ready);
    CloseHandle(worker.go);
    CloseHandle(worker.done);
    CloseHandle(worker.quit);
    CloseHandle(events[0]);
    CloseHandle(events[1]);
    DestroyWindow(window);
    pump(50);
    return !good;
}

int main(void)
{
    WNDCLASSA class = {0};
    int failures = 0;
    unsigned int i;
    POINT pointer;

    class.lpfnWndProc = window_proc;
    class.hInstance = GetModuleHandleA(NULL);
    class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    class.lpszClassName = "pending input";
    if (!RegisterClassA(&class)) return 1;
    main_thread = GetCurrentThreadId();
    GetCursorPos(&pointer);

    for (i = 0; i < ARRAYSIZE(names); i++) failures += run(i);
    SetCursorPos(pointer.x, pointer.y);     /* the next test may depend on it */
    printf("%d failures\n", failures);
    return failures != 0;
}
