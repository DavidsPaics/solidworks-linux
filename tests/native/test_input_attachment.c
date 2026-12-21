/* Exercise cross-thread focus sharing independently of any window manager. */
#include <windows.h>
#include <stdio.h>

struct worker
{
    HANDLE thread, ready;
    DWORD id;
    HWND window, children[2];
    BOOL result;
};

enum operation { FOCUS = 1, CREATE_FIRST, CREATE_SECOND, DESTROY_FIRST, DESTROY_SECOND, REPARENT_FIRST };

static HWND make_window(DWORD style, HWND parent)
{
    return CreateWindowExW(0, L"STATIC", L"SWL input attachment test", style,
                           30, 30, 240, 160, parent, NULL, GetModuleHandleW(NULL), NULL);
}

static DWORD WINAPI run_worker(void *arg)
{
    struct worker *worker = arg;
    MSG msg;

    worker->window = make_window(WS_OVERLAPPEDWINDOW, NULL);
    SetEvent(worker->ready);
    while (GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        if (msg.hwnd || msg.message != WM_APP)
        {
            DispatchMessageW(&msg);
            continue;
        }
        switch (msg.wParam)
        {
        case FOCUS:
            SetFocus(worker->window);
            worker->result = GetFocus() == worker->window;
            break;
        case CREATE_FIRST:
        case CREATE_SECOND:
            worker->result = !!(worker->children[msg.wParam - CREATE_FIRST] = make_window(WS_CHILD, (HWND)msg.lParam));
            break;
        case DESTROY_FIRST:
        case DESTROY_SECOND:
            worker->result = DestroyWindow(worker->children[msg.wParam - DESTROY_FIRST]);
            break;
        case REPARENT_FIRST:
            worker->result = !!SetParent(worker->children[0], (HWND)msg.lParam);
            break;
        }
        SetEvent(worker->ready);
    }
    return 0;
}

static BOOL wait_while_pumping(HANDLE handle)
{
    ULONGLONG deadline = GetTickCount64() + 3000;
    MSG msg;
    DWORD result;

    for (;;)
    {
        ULONGLONG now = GetTickCount64();
        if (now >= deadline) return FALSE;
        result = MsgWaitForMultipleObjectsEx(1, &handle, (DWORD)(deadline - now), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (result == WAIT_OBJECT_0) return TRUE;
        if (result != WAIT_OBJECT_0 + 1) return FALSE;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
}

static BOOL start_worker(struct worker *worker)
{
    if (!(worker->ready = CreateEventW(NULL, FALSE, FALSE, NULL))) return FALSE;
    worker->thread = CreateThread(NULL, 0, run_worker, worker, 0, &worker->id);
    return worker->thread && wait_while_pumping(worker->ready) && worker->window;
}

static BOOL stop_worker(struct worker *worker)
{
    BOOL stopped = PostThreadMessageW(worker->id, WM_QUIT, 0, 0) && wait_while_pumping(worker->thread);
    CloseHandle(worker->thread);
    CloseHandle(worker->ready);
    return stopped;
}

static BOOL command(struct worker *worker, enum operation operation, HWND parent)
{
    return PostThreadMessageW(worker->id, WM_APP, operation, (LPARAM)parent) &&
           wait_while_pumping(worker->ready) && worker->result;
}

static GUITHREADINFO input_state(DWORD thread_id)
{
    GUITHREADINFO info = { .cbSize = sizeof(info) };

    if (!GetGUIThreadInfo(thread_id, &info))
    {
        fprintf(stderr, "GetGUIThreadInfo failed (%lu)\n", (unsigned long)GetLastError());
        ExitProcess(3);
    }
    return info;
}

static BOOL shares_focus(DWORD thread_id, HWND focus)
{
    return input_state(thread_id).hwndFocus == focus;
}

static BOOL has_caret(DWORD thread_id, HWND hwnd, LONG x, LONG y)
{
    GUITHREADINFO info = input_state(thread_id);
    return info.hwndCaret == hwnd && info.rcCaret.left == x && info.rcCaret.top == y;
}

int main(void)
{
    struct worker first = {0}, second = {0};
    DWORD current = GetCurrentThreadId();
    HWND parent = make_window(WS_OVERLAPPEDWINDOW | WS_VISIBLE, NULL);
    int failures = 0;

#define REQUIRE(test) do { if (!(test)) { fprintf(stderr, "Setup failed: %s (%lu)\n", \
                                               #test, (unsigned long)GetLastError()); return 3; } } while (0)
#define CHECK(test, name) do { BOOL passed = (test); printf("%s: %s\n", name, passed ? "pass" : "FAIL"); \
                               failures += !passed; } while (0)

    REQUIRE(parent && start_worker(&first) && start_worker(&second));

    REQUIRE(SetForegroundWindow(parent) && GetForegroundWindow() == parent);
    SetFocus(parent);
    REQUIRE(shares_focus(0, parent));
    SetCapture(parent);
    REQUIRE(GetCapture() == parent);
    REQUIRE(CreateCaret(parent, NULL, 2, 10));
    REQUIRE(SetCaretPos(37, 29) && ShowCaret(parent));
    REQUIRE(has_caret(current, parent, 37, 29));
    REQUIRE(AttachThreadInput(current, first.id, TRUE));
    CHECK(GetForegroundWindow() == parent && shares_focus(0, parent),
          "foreground and focus survive attaching their thread");
    CHECK(GetCapture() == parent, "capture follows the foreground thread on attach");
    CHECK(has_caret(current, parent, 37, 29), "caret follows its window on attach");
    if (GetCapture() == parent) ReleaseCapture();
    if (input_state(current).hwndCaret == parent) DestroyCaret();

    REQUIRE(SetForegroundWindow(parent) && GetForegroundWindow() == parent);
    SetFocus(parent);
    SetCapture(parent);
    REQUIRE(GetCapture() == parent);
    REQUIRE(CreateCaret(parent, NULL, 2, 10));
    REQUIRE(SetCaretPos(51, 17) && ShowCaret(parent));
    REQUIRE(has_caret(current, parent, 51, 17));
    REQUIRE(AttachThreadInput(current, first.id, FALSE));
    CHECK(GetForegroundWindow() == parent && shares_focus(0, parent),
          "foreground and focus survive detaching their thread");
    CHECK(GetCapture() == parent && !input_state(first.id).hwndCapture, "capture leaves the old input group on detach");
    CHECK(has_caret(current, parent, 51, 17), "caret follows its window on detach");
    CHECK(!input_state(first.id).hwndCaret, "caret leaves the old input group on detach");
    if (GetCapture() == parent) ReleaseCapture();
    if (input_state(current).hwndCaret == parent) DestroyCaret();

    REQUIRE(command(&first, FOCUS, NULL));
    CHECK(!shares_focus(current, first.window), "independent queues");

    REQUIRE(command(&first, CREATE_FIRST, parent));
    REQUIRE(command(&first, CREATE_SECOND, parent));
    REQUIRE(command(&first, FOCUS, NULL));
    CHECK(shares_focus(current, first.window), "cross-thread child shares focus");
    REQUIRE(command(&first, DESTROY_SECOND, NULL));
    REQUIRE(command(&first, FOCUS, NULL));
    CHECK(shares_focus(current, first.window), "another child keeps focus shared");

    REQUIRE(command(&first, REPARENT_FIRST, second.window));
    REQUIRE(command(&first, FOCUS, NULL));
    CHECK(!shares_focus(current, first.window) && shares_focus(second.id, first.window),
          "child reparenting moves the attachment");
    REQUIRE(command(&first, DESTROY_FIRST, NULL));
    REQUIRE(command(&first, FOCUS, NULL));
    CHECK(!shares_focus(second.id, first.window), "destroying the last child detaches focus");

    REQUIRE(AttachThreadInput(current, first.id, TRUE));
    REQUIRE(command(&first, CREATE_FIRST, parent));
    REQUIRE(command(&first, DESTROY_FIRST, NULL));
    REQUIRE(command(&first, FOCUS, NULL));
    CHECK(shares_focus(current, first.window), "child destruction preserves explicit attachment");
    REQUIRE(AttachThreadInput(current, first.id, FALSE));
    REQUIRE(command(&first, FOCUS, NULL));
    CHECK(!shares_focus(current, first.window), "explicit attachment detaches separately");

    REQUIRE(AttachThreadInput(current, first.id, TRUE));
    REQUIRE(AttachThreadInput(first.id, second.id, TRUE));
    REQUIRE(command(&second, FOCUS, NULL));
    CHECK(shares_focus(current, second.window) && shares_focus(first.id, second.window), "transitive focus");
    REQUIRE(AttachThreadInput(current, second.id, TRUE));
    REQUIRE(AttachThreadInput(current, first.id, FALSE));
    REQUIRE(command(&second, FOCUS, NULL));
    CHECK(shares_focus(current, second.window) && shares_focus(first.id, second.window), "alternate attachment path");
    REQUIRE(AttachThreadInput(current, second.id, FALSE));
    REQUIRE(command(&second, FOCUS, NULL));
    CHECK(!shares_focus(current, second.window) && shares_focus(first.id, second.window), "remaining group stays attached");
    REQUIRE(AttachThreadInput(current, first.id, TRUE));
    REQUIRE(stop_worker(&first));
    REQUIRE(command(&second, FOCUS, NULL));
    CHECK(!shares_focus(current, second.window), "exit of intermediary thread splits focus groups");
    REQUIRE(stop_worker(&second));
    REQUIRE(DestroyWindow(parent));
    return failures != 0;
}
