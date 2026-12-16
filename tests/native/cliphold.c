/* Exercise OpenClipboard while another thread holds the clipboard. */
#define _WIN32_WINNT 0x0600
#include <windows.h>
#include <stdio.h>

#define PING (WM_APP + 1)

struct scenario
{
    const char *label;
    const char *class_name;
    DWORD hold_ms;
    BOOL send_messages;
    BOOL expect_open;
    ULONGLONG min_ms;
    ULONGLONG max_ms;
};

struct holder
{
    const struct scenario *scenario;
    HWND receiver;
    HANDLE ready;
    HANDLE start;
    HANDLE done;
    BOOL opened;
    unsigned int messages;
};

static LRESULT CALLBACK receive_message(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == PING) return 1;
    return DefWindowProcA(hwnd, msg, wparam, lparam);
}

static DWORD WINAPI hold_clipboard(void *arg)
{
    struct holder *holder = arg;
    const struct scenario *scenario = holder->scenario;
    HWND hwnd;
    DWORD status = 0;

    hwnd = CreateWindowA(scenario->class_name, "", 0, 0, 0, 1, 1, HWND_MESSAGE, NULL,
                         GetModuleHandleA(NULL), NULL);
    holder->opened = hwnd && OpenClipboard(hwnd);
    SetEvent(holder->ready);
    if (!holder->opened) status = 1;
    else if (WaitForSingleObject(holder->start, 5000) != WAIT_OBJECT_0) status = 1;
    else if (scenario->send_messages)
    {
        ULONGLONG begin = GetTickCount64();
        while (GetTickCount64() - begin < scenario->hold_ms &&
               WaitForSingleObject(holder->done, 0) == WAIT_TIMEOUT)
        {
            DWORD_PTR result;
            if (SendMessageTimeoutA(holder->receiver, PING, 0, 0, SMTO_BLOCK, 50, &result) && result == 1)
                ++holder->messages;
        }
    }
    else WaitForSingleObject(holder->done, scenario->hold_ms);

    if (holder->opened && !CloseClipboard()) status = 1;
    if (hwnd) DestroyWindow(hwnd);
    return status;
}

static BOOL run_scenario(HWND receiver, const struct scenario *scenario)
{
    struct holder holder = {0};
    HANDLE thread = NULL;
    ULONGLONG start, elapsed;
    DWORD thread_status;
    BOOL opened, passed = FALSE;

    holder.scenario = scenario;
    holder.receiver = receiver;
    holder.ready = CreateEventA(NULL, TRUE, FALSE, NULL);
    holder.start = CreateEventA(NULL, TRUE, FALSE, NULL);
    holder.done = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!holder.ready || !holder.start || !holder.done) goto done;
    thread = CreateThread(NULL, 0, hold_clipboard, &holder, 0, NULL);
    if (!thread) goto done;
    if (WaitForSingleObject(holder.ready, 5000) != WAIT_OBJECT_0 || !holder.opened)
    {
        fprintf(stderr, "%s: clipboard holder failed to start\n", scenario->label);
        SetEvent(holder.start);
        SetEvent(holder.done);
        goto done;
    }

    start = GetTickCount64();
    SetEvent(holder.start);
    opened = OpenClipboard(NULL);
    elapsed = GetTickCount64() - start;
    if (opened) CloseClipboard();
    SetEvent(holder.done);
    if (WaitForSingleObject(thread, 7000) != WAIT_OBJECT_0) ExitProcess(1);
    if (!GetExitCodeThread(thread, &thread_status) || thread_status) goto done;
    passed = opened == scenario->expect_open && elapsed >= scenario->min_ms && elapsed <= scenario->max_ms &&
             (!scenario->send_messages || holder.messages >= 200);
    printf("%s: %s after %llu ms, %u sent messages (%s)\n", scenario->label,
           opened ? "opened" : "blocked", (unsigned long long)elapsed, holder.messages,
           passed ? "pass" : "fail");

done:
    if (thread)
    {
        if (WaitForSingleObject(thread, 7000) != WAIT_OBJECT_0) ExitProcess(1);
        CloseHandle(thread);
    }
    if (holder.done) CloseHandle(holder.done);
    if (holder.start) CloseHandle(holder.start);
    if (holder.ready) CloseHandle(holder.ready);
    return passed;
}

int main(void)
{
    static const char bridge[] = "__wine_clipboard_manager";
    static const char other[] = "cliphold_other_class";
    static const struct scenario scenarios[] = {
        {"bridge", bridge, 300, FALSE, TRUE, 250, 1500},
        {"bridge with sent messages", bridge, 900, TRUE, TRUE, 800, 1700},
        {"bridge timeout", bridge, 3000, TRUE, FALSE, 1900, 2800},
        {"other", other, 900, FALSE, FALSE, 0, 250},
    };
    WNDCLASSA wc = {0};
    HWND receiver;
    BOOL passed = TRUE;
    unsigned int i;

    setvbuf(stdout, NULL, _IONBF, 0);
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpfnWndProc = receive_message;
    wc.lpszClassName = bridge;
    if (!RegisterClassA(&wc)) return 1;
    wc.lpszClassName = other;
    if (!RegisterClassA(&wc)) return 1;
    receiver = CreateWindowA(other, "", 0, 0, 0, 1, 1, HWND_MESSAGE, NULL, wc.hInstance, NULL);
    if (!receiver) return 1;
    for (i = 0; i < sizeof(scenarios) / sizeof(scenarios[0]); ++i)
        if (!run_scenario(receiver, &scenarios[i])) passed = FALSE;
    DestroyWindow(receiver);
    return passed ? 0 : 1;
}
