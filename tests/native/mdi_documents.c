/* SLDWORKS.exe SECONDS: a window with three documents, to test scripts/document-windows.c without SOLIDWORKS.
 * Prints "active: NAME" and "close: NAME". The M key opens and closes a box that locks the other documents,
 * as SOLIDWORKS' Modify box does. The Q key does the same with a question that locks the main window, which is
 * unlocked again after a second, as when a file is opened from outside. */
#define UNICODE
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static HWND client;

static void report(const char *what, HWND hwnd)
{
    char title[100];
    GetWindowTextA(hwnd, title, sizeof(title));
    printf("%s: %s\n", what, title);
    fflush(stdout);
}

static LRESULT CALLBACK document_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT)
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        HBRUSH brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        FillRect(dc, &ps.rcPaint, brush);
        DeleteObject(brush);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_MDIACTIVATE && (HWND)lp == hwnd) report("active", hwnd);
    if (msg == WM_CLOSE) report("close", hwnd);
    return DefMDIChildProcW(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK frame_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_TIMER && wp == 2) { KillTimer(hwnd, 2); EnableWindow(hwnd, TRUE); return 0; }
    if (msg == WM_TIMER) DestroyWindow(hwnd);
    if (msg == WM_DESTROY) PostQuitMessage(0);
    return DefFrameProcW(hwnd, client, msg, wp, lp);
}

static void toggle_question(HWND frame)
{
    static HWND question;
    if (question) { DestroyWindow(question); question = NULL; return; }
    question = CreateWindowExW(0, L"Static", L"Stand-in question", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               400, 300, 200, 100, frame, NULL, NULL, NULL);
    EnableWindow(frame, FALSE);
    SetTimer(frame, 2, 1000, NULL);
}

static void toggle_box(HWND frame)
{
    static HWND box;
    HWND document, active = (HWND)SendMessageW(client, WM_MDIGETACTIVE, 0, 0);
    for (document = GetWindow(client, GW_CHILD); document; document = GetWindow(document, GW_HWNDNEXT))
        EnableWindow(document, box || document == active);
    if (box) { DestroyWindow(box); box = NULL; }
    else box = CreateWindowExW(0, L"Static", L"Stand-in box", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               400, 300, 200, 100, frame, NULL, NULL, NULL);
}

int main(int argc, char **argv)
{
    static const COLORREF colors[] = {RGB(200, 80, 80), RGB(80, 160, 80), RGB(80, 80, 200)};
    HINSTANCE inst = GetModuleHandleW(NULL);
    CLIENTCREATESTRUCT create = {0, 1000};
    WNDCLASSW wc = {.hInstance = inst, .hbrBackground = (HBRUSH)(COLOR_APPWORKSPACE + 1)};
    HWND frame, document;
    RECT rect;
    MSG msg;
    int i;

    SetProcessDPIAware();
    wc.lpfnWndProc = frame_proc; wc.lpszClassName = L"Stand-in frame"; RegisterClassW(&wc);
    wc.lpfnWndProc = document_proc; wc.lpszClassName = L"Stand-in document"; RegisterClassW(&wc);
    frame = CreateWindowExW(0, L"Stand-in frame", L"SOLIDWORKS stand-in", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE,
                            100, 80, 900, 600, NULL, NULL, inst, NULL);
    GetClientRect(frame, &rect);
    GetClassInfoW(NULL, L"MDICLIENT", &wc);
    wc.hInstance = inst; wc.lpszClassName = L"swMdiClient"; RegisterClassW(&wc);     /* SOLIDWORKS' name for it */
    client = CreateWindowExW(0, L"swMdiClient", NULL, WS_CHILD | WS_CLIPCHILDREN | WS_VISIBLE, 0, 0, rect.right, rect.bottom,
                             frame, NULL, inst, &create);
    for (i = 0; i < 3; i++)
    {
        WCHAR title[20];
        wsprintfW(title, L"Part%d", i + 1);
        document = CreateWindowExW(WS_EX_MDICHILD, L"Stand-in document", title, WS_CHILD | WS_VISIBLE | WS_OVERLAPPEDWINDOW | WS_MAXIMIZE,
                                   0, 0, 400, 300, client, NULL, inst, NULL);
        SetWindowLongPtrW(document, GWLP_USERDATA, colors[i]);
        InvalidateRect(document, NULL, TRUE);
    }
    SetTimer(frame, 1, (argc > 1 ? atoi(argv[1]) : 30) * 1000, NULL);
    while (GetMessageW(&msg, NULL, 0, 0) > 0)
        if (msg.message == WM_KEYDOWN && msg.wParam == 'M') toggle_box(frame);
        else if (msg.message == WM_KEYDOWN && msg.wParam == 'Q') toggle_question(frame);
        else if (!TranslateMDISysAccel(client, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return 0;
}
