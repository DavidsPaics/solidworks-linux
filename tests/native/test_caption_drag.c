/* Exercise a client-drawn caption with input on a private display. */
#include <windows.h>
#include <windowsx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *mode;
static DWORD ui_thread;
static HANDLE pressed, entered, exited, doubled, vetoed;

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    RECT rect;
    switch (msg) {
    case WM_NCCALCSIZE:
        return 0;
    case WM_NCHITTEST:
        GetWindowRect(hwnd, &rect);
        return GET_Y_LPARAM(lparam) < rect.top + 36 ? HTCAPTION : HTCLIENT;
    case WM_NCLBUTTONDOWN:
        SetEvent(pressed);
        break;
    case WM_NCLBUTTONDBLCLK:
        SetEvent(doubled);
        break;
    case WM_SYSCOMMAND:
        if ((wparam & 0xfff0) == SC_RESTORE && !strcmp(mode, "veto")) {
            SetEvent(vetoed);
            return 0;
        }
        break;
    case WM_ENTERSIZEMOVE:
        SetEvent(entered);
        break;
    case WM_EXITSIZEMOVE:
        SetEvent(exited);
        break;
    }
    return DefWindowProcA(hwnd, msg, wparam, lparam);
}

static BOOL mouse(DWORD flags)
{
    INPUT input = { .type = INPUT_MOUSE, .mi = { .dwFlags = flags } };
    return SendInput(1, &input, sizeof(input)) == 1;
}

static BOOL move_cursor(int x, int y)
{
    const int width = GetSystemMetrics(SM_CXVIRTUALSCREEN), height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    INPUT input = { .type = INPUT_MOUSE, .mi = {
        .dx = ((x - GetSystemMetrics(SM_XVIRTUALSCREEN)) * 65536 + width - 1) / width,
        .dy = ((y - GetSystemMetrics(SM_YVIRTUALSCREEN)) * 65536 + height - 1) / height,
        .dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK,
    } };
    return SendInput(1, &input, sizeof(input)) == 1;
}

static BOOL escape(void)
{
    INPUT input[] = {
        { .type = INPUT_KEYBOARD, .ki = { .wVk = VK_ESCAPE } },
        { .type = INPUT_KEYBOARD, .ki = { .wVk = VK_ESCAPE, .dwFlags = KEYEVENTF_KEYUP } },
    };
    return SendInput(ARRAYSIZE(input), input, sizeof(*input)) == ARRAYSIZE(input);
}

static BOOL wait_event(HANDLE event, const char *what)
{
    if (WaitForSingleObject(event, 2500) == WAIT_OBJECT_0) return TRUE;
    fprintf(stderr, "%s: timed out waiting for %s\n", mode, what);
    return FALSE;
}

static BOOL wait_position(HWND hwnd, const RECT *reference, int delta)
{
    for (unsigned int i = 0; i < 100; ++i) {
        RECT rect;
        if (!GetWindowRect(hwnd, &rect)) return FALSE;
        if (abs(rect.left - reference->left - delta) <= 2 &&
            abs(rect.top - reference->top - delta) <= 2) return TRUE;
        Sleep(25);
    }
    return FALSE;
}

static BOOL check(HWND hwnd)
{
    RECT rect, restored, moved;
    WINDOWPLACEMENT initial = { .length = sizeof(initial) }, final = { .length = sizeof(final) };
    DWORD_PTR result;
    GUITHREADINFO info = { .cbSize = sizeof(info) };
    BOOL drag = !strcmp(mode, "drag"), cancel_move = !strcmp(mode, "cancel-move");
    BOOL cancel = !strcmp(mode, "cancel"), veto = !strcmp(mode, "veto");
    BOOL esc = !strcmp(mode, "escape"), dblclk = !strcmp(mode, "double");
    BOOL jitter = !strcmp(mode, "jitter");
    int x, y;

    for (unsigned int i = 0; i < 100 && GetForegroundWindow() != hwnd; ++i) Sleep(25);
    Sleep(300); /* Let the window manager finish mapping and positioning the new window. */
    if (GetForegroundWindow() != hwnd || !GetWindowRect(hwnd, &rect) || !IsZoomed(hwnd) ||
        !GetWindowPlacement(hwnd, &initial)) {
        fprintf(stderr, "%s: fixture not active with expected window state\n", mode);
        return FALSE;
    }
    x = rect.left + 250;
    y = rect.top + 19;
    if (!move_cursor(x, y)) return FALSE;
    if (!mouse(MOUSEEVENTF_LEFTDOWN) || !wait_event(pressed, "caption press")) return FALSE;
    if (cancel && !SendMessageTimeoutA(hwnd, WM_CANCELMODE, 0, 0, SMTO_ABORTIFHUNG, 2500, &result))
        return FALSE;
    if (drag || esc || veto || cancel || cancel_move) {
        if (!move_cursor(x + 40, y + 56)) return FALSE;
    }
    if (drag || esc || cancel_move) {
        if (!wait_event(entered, "move loop")) return FALSE;
        Sleep(150);
        if (IsZoomed(hwnd) || !GetWindowRect(hwnd, &restored)) return FALSE;
        const int grip_x = 250 * (restored.right - restored.left) / (rect.right - rect.left);
        if (abs(restored.left + grip_x - x - 40) > 2 || abs(restored.top + 19 - y - 56) > 2) {
            fprintf(stderr, "%s: restored window did not keep its caption under the cursor\n", mode);
            return FALSE;
        }
        if (!move_cursor(x + 140, y + 156) ||
            !wait_position(hwnd, &restored, 100)) {
            fprintf(stderr, "%s: window did not follow the cursor after entering the move loop\n", mode);
            return FALSE;
        }
    }
    if (cancel_move) {
        if (!GetWindowRect(hwnd, &moved) ||
            !SendMessageTimeoutA(hwnd, WM_CANCELMODE, 0, 0, SMTO_ABORTIFHUNG, 2500, &result) ||
            !wait_event(exited, "move cancellation") || !move_cursor(x + 190, y + 190))
            return FALSE;
        Sleep(200);
        if (!wait_position(hwnd, &moved, 0)) {
            fprintf(stderr, "%s: window moved after capture was released\n", mode);
            return FALSE;
        }
    }
    if (veto && !wait_event(vetoed, "restore request")) return FALSE;
    if (jitter && !move_cursor(x + 1, y + 1)) return FALSE;
    if (esc && (!escape() || !wait_event(exited, "move cancellation"))) return FALSE;
    if (!mouse(MOUSEEVENTF_LEFTUP)) return FALSE;
    if (dblclk && (!mouse(MOUSEEVENTF_LEFTDOWN) || !mouse(MOUSEEVENTF_LEFTUP) ||
                   !wait_event(doubled, "double click"))) return FALSE;
    if (drag && !wait_event(exited, "move completion")) return FALSE;
    Sleep(200);
    if (!GetGUIThreadInfo(ui_thread, &info) || info.hwndCapture || info.hwndMoveSize ||
        !!IsZoomed(hwnd) != !(drag || cancel_move || dblclk)) {
        fprintf(stderr, "%s: final zoomed=%d capture=%p move=%p\n", mode, IsZoomed(hwnd),
                info.hwndCapture, info.hwndMoveSize);
        return FALSE;
    }
    if (!(drag || cancel_move || esc) && WaitForSingleObject(entered, 0) != WAIT_TIMEOUT) return FALSE;
    if (esc && (!GetWindowPlacement(hwnd, &final) ||
                !EqualRect(&initial.rcNormalPosition, &final.rcNormalPosition))) {
        const RECT *before = &initial.rcNormalPosition, *after = &final.rcNormalPosition;
        fprintf(stderr, "%s: normal position before %ld,%ld-%ld,%ld after %ld,%ld-%ld,%ld\n",
                mode, before->left, before->top, before->right, before->bottom,
                after->left, after->top, after->right, after->bottom);
        return FALSE;
    }
    return TRUE;
}

static DWORD WINAPI run_case(void *arg)
{
    BOOL pass = check(arg);
    /* Release test input and close the fixture even after an assertion failed. */
    if (!pass) mouse(MOUSEEVENTF_LEFTUP);
    if (!pass) fprintf(stderr, "%s: caption test failed\n", mode);
    else printf("%s: passed\n", mode);
    PostThreadMessageA(ui_thread, WM_QUIT, !pass, 0);
    return !pass;
}

int main(int argc, char **argv)
{
    const DWORD style = WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    WNDCLASSA wc = {
        .style = CS_DBLCLKS,
        .lpfnWndProc = window_proc,
        .hInstance = GetModuleHandleA(NULL),
        .hCursor = LoadCursorA(NULL, IDC_ARROW),
        .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1),
        .lpszClassName = "CaptionDragFixture",
    };
    HWND hwnd;
    MSG msg;
    HANDLE thread;
    int status;

    if (argc != 2) return 2;
    mode = argv[1];
    ui_thread = GetCurrentThreadId();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    pressed = CreateEventA(NULL, TRUE, FALSE, NULL);
    entered = CreateEventA(NULL, TRUE, FALSE, NULL);
    exited = CreateEventA(NULL, TRUE, FALSE, NULL);
    doubled = CreateEventA(NULL, TRUE, FALSE, NULL);
    vetoed = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!pressed || !entered || !exited || !doubled || !vetoed || !RegisterClassA(&wc)) return 2;
    hwnd = CreateWindowA(wc.lpszClassName, "SWL caption drag fixture", style,
                         180, 160, 660, 480, NULL, NULL, wc.hInstance, NULL);
    if (!hwnd) return 2;
    ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    thread = CreateThread(NULL, 0, run_case, hwnd, 0, NULL);
    if (!thread) return 2;
    while ((status = GetMessageA(&msg, NULL, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    if (WaitForSingleObject(thread, 3000) != WAIT_OBJECT_0) return 2;
    return status < 0 ? 2 : (int)msg.wParam;
}
