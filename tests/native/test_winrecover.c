/* Run with winrecover.exe in the working directory on an isolated Wine display. */
#include <windows.h>
#include <stdio.h>

static DWORD run_recovery(void)
{
    char command[] = "winrecover.exe swl-test-recovery-owner";
    STARTUPINFOA startup = { .cb = sizeof(startup) };
    PROCESS_INFORMATION process;
    ULONGLONG deadline;
    DWORD status = ~0u;

    if (!CreateProcessA("winrecover.exe", command, NULL, NULL, FALSE, 0, NULL, NULL,
                        &startup, &process)) {
        fprintf(stderr, "could not start winrecover.exe: %lu\n", GetLastError());
        return status;
    }
    CloseHandle(process.hThread);
    deadline = GetTickCount64() + 10000;
    while (GetTickCount64() < deadline) {
        MSG msg;
        DWORD wait = MsgWaitForMultipleObjects(1, &process.hProcess, FALSE, 100, QS_ALLINPUT);

        if (wait == WAIT_OBJECT_0) {
            GetExitCodeProcess(process.hProcess, &status);
            CloseHandle(process.hProcess);
            return status;
        }
        /* Recovery sends window messages to this thread while the helper runs. */
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
    }
    fprintf(stderr, "winrecover.exe timed out\n");
    TerminateProcess(process.hProcess, WAIT_TIMEOUT);
    CloseHandle(process.hProcess);
    return WAIT_TIMEOUT;
}

struct frozen_window {
    HANDLE ready;
    HANDLE stop;
    HWND hwnd;
    RECT rect;
};

static DWORD WINAPI create_frozen_window(void *arg)
{
    struct frozen_window *window = arg;

    window->hwnd = CreateWindowExA(WS_EX_NOACTIVATE, "STATIC", "swl-test-recovery-owner unresponsive",
                                  WS_OVERLAPPEDWINDOW | WS_VISIBLE, window->rect.left, window->rect.top,
                                  200, 150, NULL, NULL, NULL, NULL);
    if (window->hwnd) GetWindowRect(window->hwnd, &window->rect);
    SetEvent(window->ready);
    WaitForSingleObject(window->stop, 20000);
    if (window->hwnd) DestroyWindow(window->hwnd);
    return 0;
}

int main(void)
{
    const struct window {
        const char *title;
        DWORD style;
        BOOL owned;
        BOOL recover;
        int show;
    } windows[] = {
        { "swl-test-recovery-owner", WS_OVERLAPPEDWINDOW, FALSE, TRUE, SW_SHOWNORMAL },
        { "Modal dialog", WS_POPUP | WS_CAPTION | WS_SYSMENU, TRUE, TRUE, SW_SHOWNORMAL },
        { "Uncaptioned popup", WS_POPUP, TRUE, FALSE, SW_SHOWNORMAL },
        { "Unrelated application", WS_OVERLAPPEDWINDOW, FALSE, FALSE, SW_SHOWNORMAL },
        { "swl-test-recovery-owner maximized", WS_OVERLAPPEDWINDOW, FALSE, TRUE, SW_SHOWMAXIMIZED },
        { "swl-test-recovery-owner minimized", WS_OVERLAPPEDWINDOW, FALSE, TRUE, SW_MINIMIZE },
        { "swl-test-recovery-owner minimized from maximized", WS_OVERLAPPEDWINDOW, FALSE, TRUE, SW_SHOWMINIMIZED },
    };
    HWND handles[ARRAYSIZE(windows)];
    RECT before[ARRAYSIZE(windows)], after;
    MONITORINFO primary = { .cbSize = sizeof(primary) };
    BOOL passed = TRUE;
    struct frozen_window frozen = {0};
    HANDLE thread;

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!GetMonitorInfoA(MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTOPRIMARY), &primary)) return 1;
    for (unsigned int i = 0; i < ARRAYSIZE(windows); i++) {
        handles[i] = CreateWindowA("STATIC", windows[i].title, windows[i].style | WS_VISIBLE,
                                  primary.rcWork.right + 200, primary.rcWork.top + 100,
                                  200, 150, windows[i].owned ? handles[0] : NULL, NULL, NULL, NULL);
        if (!handles[i] || !GetWindowRect(handles[i], &before[i])) return 1;
        if (before[i].left < primary.rcWork.right) {
            fprintf(stderr, "the window manager moved %s onto the screen\n", windows[i].title);
            return 1;
        }
        if (windows[i].show == SW_SHOWMINIMIZED) ShowWindow(handles[i], SW_SHOWMAXIMIZED);
        if (windows[i].show != SW_SHOWNORMAL) ShowWindow(handles[i], windows[i].show);
    }
    EnableWindow(handles[0], FALSE);

    if (run_recovery()) return 1;

    for (unsigned int i = 0; i < ARRAYSIZE(windows); i++) {
        BOOL maximized = windows[i].show == SW_SHOWMAXIMIZED || windows[i].show == SW_SHOWMINIMIZED;

        if (IsIconic(handles[i]) || !!IsZoomed(handles[i]) != maximized) {
            fprintf(stderr, "%s: minimized=%d maximized=%d (expected 0/%d)\n",
                    windows[i].title, IsIconic(handles[i]), IsZoomed(handles[i]), maximized);
            passed = FALSE;
        }
        if (maximized) ShowWindow(handles[i], SW_SHOWNORMAL);
        if (!GetWindowRect(handles[i], &after) || !IsWindowVisible(handles[i]) ||
            (windows[i].recover ? !PtInRect(&primary.rcWork, (POINT){after.left, after.top})
                                : !EqualRect(&before[i], &after))) {
            fprintf(stderr, "unexpected window position or visibility for %s\n", windows[i].title);
            passed = FALSE;
        }
    }

    frozen.rect.left = primary.rcWork.right + 200;
    frozen.rect.top = primary.rcWork.top + 100;
    frozen.ready = CreateEventA(NULL, TRUE, FALSE, NULL);
    frozen.stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!frozen.ready || !frozen.stop) return 1;
    /* Combine a frozen window with a responsive window that still needs moving. */
    if (!SetWindowPos(handles[0], NULL, primary.rcWork.right + 200, primary.rcWork.top + 100,
                      0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE)) return 1;
    thread = CreateThread(NULL, 0, create_frozen_window, &frozen, 0, NULL);
    if (!thread || WaitForSingleObject(frozen.ready, 5000) != WAIT_OBJECT_0 || !frozen.hwnd) return 1;
    if (run_recovery() != 1 || !GetWindowRect(frozen.hwnd, &after) ||
        !IsWindowVisible(frozen.hwnd) || !EqualRect(&frozen.rect, &after)) {
        fprintf(stderr, "unexpected recovery result for the unresponsive window\n");
        passed = FALSE;
    }
    if (!GetWindowRect(handles[0], &after) || !PtInRect(&primary.rcWork, (POINT){after.left, after.top})) {
        fprintf(stderr, "responsive owner was not recovered alongside the unresponsive window\n");
        passed = FALSE;
    }
    SetEvent(frozen.stop);
    if (WaitForSingleObject(thread, 5000) != WAIT_OBJECT_0) return 1;
    CloseHandle(thread);
    CloseHandle(frozen.stop);
    CloseHandle(frozen.ready);
    if (passed) puts("Window recovery checks passed");
    return !passed;
}
