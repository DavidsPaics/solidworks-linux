/*
 * deferbits.exe: windows moved together with DeferWindowPos must not carry each other's pixels.
 *
 * Windows moves all the windows of a DeferWindowPos batch at once. Wine moved them one after the
 * other, and each window copied its old contents along: a window whose old position had just been
 * covered by a window moved earlier in the batch copied that window's pixels, and since copied
 * pixels count as valid, it was never repainted. SOLIDWORKS' PropertyManager pages (the Hole Wizard
 * after choosing the slot type, for example) then showed pieces of labels inside edit boxes.
 *
 * Child A (red) moves into the old position of child B (blue), which moves further down, in one
 * batch. After the batch and the repaint, B's new position must be blue. Exit 0 if all checks pass.
 * Build: x86_64-w64-mingw32-gcc -O2 -o deferbits.exe deferbits.c -lgdi32 -luser32
 */
#include <windows.h>
#include <stdio.h>

static int failures;

static LRESULT CALLBACK child_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT)
    {
        PAINTSTRUCT ps;
        RECT rc;
        HDC dc = BeginPaint(hwnd, &ps);
        HBRUSH brush = CreateSolidBrush((COLORREF)GetWindowLongPtrA(hwnd, GWLP_USERDATA));
        GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, brush);
        DeleteObject(brush);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void pump(void)
{
    MSG msg;
    DWORD end = GetTickCount() + 300;
    while (GetTickCount() < end)
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(10);
    }
}

static void check(HWND hwnd, const char *name, COLORREF want)
{
    HDC dc = GetDC(hwnd);
    COLORREF got = GetPixel(dc, 50, 20);
    ReleaseDC(hwnd, dc);
    printf("%s: %s shows #%02X%02X%02X, wanted #%02X%02X%02X\n", got == want ? "ok" : "FAIL", name,
           GetRValue(got), GetGValue(got), GetBValue(got), GetRValue(want), GetGValue(want), GetBValue(want));
    if (got != want) failures++;
}

int main(void)
{
    WNDCLASSA wc = {0, child_proc, 0, 0, GetModuleHandleA(NULL), 0, LoadCursorA(0, (LPCSTR)IDC_ARROW), 0, 0, "swl_deferbits_child"};
    WNDCLASSA pc = {0, DefWindowProcA, 0, 0, GetModuleHandleA(NULL), 0, LoadCursorA(0, (LPCSTR)IDC_ARROW),
                    (HBRUSH)(COLOR_WINDOW + 1), 0, "swl_deferbits"};
    HWND parent, a, b;
    HDWP dwp;

    RegisterClassA(&wc);
    RegisterClassA(&pc);
    parent = CreateWindowA("swl_deferbits", "deferbits", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE,
                           100, 100, 300, 260, 0, 0, 0, 0);
    a = CreateWindowA("swl_deferbits_child", "A", WS_CHILD | WS_VISIBLE, 10, 10, 100, 40, parent, 0, 0, 0);
    b = CreateWindowA("swl_deferbits_child", "B", WS_CHILD | WS_VISIBLE, 10, 60, 100, 40, parent, 0, 0, 0);
    SetWindowLongPtrA(a, GWLP_USERDATA, RGB(255, 0, 0));
    SetWindowLongPtrA(b, GWLP_USERDATA, RGB(0, 0, 255));
    UpdateWindow(parent);
    RedrawWindow(parent, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    pump();
    check(a, "A before the move", RGB(255, 0, 0));
    check(b, "B before the move", RGB(0, 0, 255));

    dwp = BeginDeferWindowPos(2);
    dwp = DeferWindowPos(dwp, a, 0, 10, 60, 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
    dwp = DeferWindowPos(dwp, b, 0, 10, 110, 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
    EndDeferWindowPos(dwp);
    UpdateWindow(parent);
    pump();
    check(a, "A after the batch (in B's old place)", RGB(255, 0, 0));
    check(b, "B after the batch", RGB(0, 0, 255));

    DestroyWindow(parent);
    printf("%d failures\n", failures);
    return failures != 0;
}
