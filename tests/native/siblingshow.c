/*
 * siblingshow.exe: a child window shown under a visible sibling must be painted once the sibling hides.
 *
 * Arrangement of SOLIDWORKS' Material dialog: a tab control (WS_CLIPSIBLINGS) at the bottom of the
 * z-order, property pages and a "Select a material" static above it, all overlapping and without
 * WS_CLIPSIBLINGS, in a dialog without WS_CLIPCHILDREN. On the first selection SOLIDWORKS shows the
 * page, invalidates it (RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN) and hides the static. Under Wine
 * the page area stayed blank until something else repainted it.
 * Exit 0 if all checks pass. Build: x86_64-w64-mingw32-gcc -O2 -o siblingshow.exe siblingshow.c -lgdi32 -luser32
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>

static int failures;

static LRESULT CALLBACK color_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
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
    DWORD end = GetTickCount() + 400;
    while (GetTickCount() < end)
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(10);
    }
}

static void check(HWND parent, int x, int y, const char *what, COLORREF want)
{
    HDC dc = GetDC(parent);
    COLORREF got = GetPixel(dc, x, y);
    ReleaseDC(parent, dc);
    printf("%s: %s shows #%02X%02X%02X, wanted #%02X%02X%02X\n", got == want ? "ok" : "FAIL", what,
           GetRValue(got), GetGValue(got), GetBValue(got), GetRValue(want), GetGValue(want), GetBValue(want));
    if (got != want) failures++;
}

static void activate_v6(void)
{
    static const char manifest[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" "
        "version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
        "</dependentAssembly></dependency></assembly>";
    char path[MAX_PATH];
    ACTCTXA ctx = {sizeof ctx};
    ULONG_PTR cookie;
    DWORD written;
    HANDLE file, actctx;

    GetTempPathA(sizeof path, path);
    strcat(path, "siblingshow.manifest");
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, manifest, sizeof manifest - 1, &written, NULL);
    CloseHandle(file);
    ctx.lpSource = path;
    actctx = CreateActCtxA(&ctx);
    if (actctx != INVALID_HANDLE_VALUE) ActivateActCtx(actctx, &cookie);
}

static HWND child(HWND parent, DWORD style, int x, int y, int w, int h, COLORREF color, HWND after)
{
    HWND hwnd = CreateWindowA("swl_sibling_child", "", WS_CHILD | style, x, y, w, h, parent, 0, 0, 0);
    SetWindowLongPtrA(hwnd, GWLP_USERDATA, color);
    SetWindowPos(hwnd, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    return hwnd;
}

int main(void)
{
    WNDCLASSA wc = {0, color_proc, 0, 0, GetModuleHandleA(NULL), 0, LoadCursorA(0, (LPCSTR)IDC_ARROW), 0, 0, "swl_sibling_child"};
    WNDCLASSA pc = {0, DefWindowProcA, 0, 0, GetModuleHandleA(NULL), 0, LoadCursorA(0, (LPCSTR)IDC_ARROW),
                    (HBRUSH)(COLOR_BTNFACE + 1), 0, "swl_sibling_parent"};
    HWND parent, tab, page, label, field;

    RegisterClassA(&wc);
    RegisterClassA(&pc);
    parent = CreateWindowA("swl_sibling_parent", "siblingshow", WS_POPUP | WS_CAPTION | WS_VISIBLE, 100, 100, 320, 260, 0, 0, 0, 0);
    /* children are created top of the z-order first, like the dialog's: label, page, then the tab control */
    tab   = child(parent, WS_VISIBLE | WS_CLIPSIBLINGS, 10, 10, 280, 200, RGB(255, 255, 255), HWND_BOTTOM);
    page  = child(parent, 0, 20, 30, 260, 170, RGB(0, 0, 255), HWND_TOP);
    label = child(parent, WS_VISIBLE, 20, 30, 260, 170, RGB(0, 255, 0), HWND_TOP);
    field = child(page, WS_VISIBLE, 20, 20, 100, 30, RGB(255, 0, 0), HWND_TOP);
    UpdateWindow(parent);
    pump();
    check(parent, 60, 120, "label before the selection", RGB(0, 255, 0));

    /* what SOLIDWORKS does on the first selection */
    ShowWindow(page, SW_SHOW);
    InvalidateRect(page, NULL, TRUE);
    RedrawWindow(page, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    ShowWindow(label, SW_HIDE);
    pump();
    check(parent, 200, 120, "page after the selection", RGB(0, 0, 255));
    check(parent, 60, 60, "field on the page", RGB(255, 0, 0));

    /* the tab control then repaints its body: WS_CLIPSIBLINGS keeps it off the page above it */
    RedrawWindow(tab, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    pump();
    check(parent, 200, 120, "page after the tab control repainted", RGB(0, 0, 255));
    check(parent, 60, 60, "field after the tab control repainted", RGB(255, 0, 0));
    (void)field;
    DestroyWindow(parent);

    /* the same with a real (themed) tab control under the page, as in the Material dialog */
    {
        INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_TAB_CLASSES};
        TCITEMA item = {TCIF_TEXT};
        activate_v6();
        InitCommonControlsEx(&icc);
        parent = CreateWindowA("swl_sibling_parent", "siblingshow tab", WS_POPUP | WS_CAPTION | WS_VISIBLE, 100, 100, 320, 260, 0, 0, 0, 0);
        tab = CreateWindowA(WC_TABCONTROLA, "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 10, 10, 280, 200, parent, 0, 0, 0);
        item.pszText = (char *)"Properties";
        SendMessageA(tab, TCM_INSERTITEMA, 0, (LPARAM)&item);
        page = child(parent, WS_VISIBLE, 20, 40, 260, 160, RGB(0, 0, 255), HWND_TOP);
        UpdateWindow(parent);
        pump();
        check(parent, 200, 120, "page above a tab control", RGB(0, 0, 255));
        RedrawWindow(tab, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        pump();
        check(parent, 200, 120, "page after the tab control repainted", RGB(0, 0, 255));
        DestroyWindow(parent);

        /* SOLIDWORKS' pages and the "Select a material" label are WS_EX_TRANSPARENT. A transparent
         * window is painted after the siblings below it that need painting at the same time; Wine
         * did that for WM_PAINT from the message loop but not for UpdateWindow / RDW_UPDATENOW,
         * where the tab control then painted over the label and the page. */
        parent = CreateWindowA("swl_sibling_parent", "siblingshow transparent", WS_POPUP | WS_CAPTION | WS_VISIBLE, 100, 100, 320, 260, 0, 0, 0, 0);
        tab = CreateWindowA(WC_TABCONTROLA, "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 10, 10, 280, 200, parent, 0, 0, 0);
        SendMessageA(tab, TCM_INSERTITEMA, 0, (LPARAM)&item);
        page = CreateWindowExA(WS_EX_TRANSPARENT, "swl_sibling_child", "", WS_CHILD, 20, 40, 260, 160, parent, 0, 0, 0);
        SetWindowLongPtrA(page, GWLP_USERDATA, RGB(0, 0, 255));
        SetWindowPos(page, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        label = CreateWindowExA(WS_EX_TRANSPARENT, "swl_sibling_child", "", WS_CHILD | WS_VISIBLE, 20, 40, 260, 160, parent, 0, 0, 0);
        SetWindowLongPtrA(label, GWLP_USERDATA, RGB(0, 255, 0));
        SetWindowPos(label, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        field = child(page, WS_VISIBLE, 20, 20, 100, 30, RGB(255, 0, 0), HWND_TOP);
        UpdateWindow(parent);
        pump();
        check(parent, 200, 120, "transparent label over the tab control after UpdateWindow", RGB(0, 255, 0));

        /* SOLIDWORKS' first selection: show the page, paint it now, hide the label */
        ShowWindow(page, SW_SHOW);
        InvalidateRect(page, NULL, TRUE);
        RedrawWindow(page, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        ShowWindow(label, SW_HIDE);
        pump();
        check(parent, 200, 120, "transparent page after the label is hidden", RGB(0, 0, 255));
        check(parent, 60, 80, "field on the transparent page", RGB(255, 0, 0));

        /* what SOLIDWORKS hit: the tab control is invalid too when the page is painted by itself
         * (RDW_UPDATENOW without RDW_ALLCHILDREN); the page's controls then come from the message
         * loop and must wait for the tab control below the page, or it paints over them */
        RedrawWindow(tab, NULL, NULL, RDW_INVALIDATE | RDW_ERASE);
        RedrawWindow(page, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        RedrawWindow(page, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        pump();
        check(parent, 60, 80, "field on the page after the page was painted by itself", RGB(255, 0, 0));
    }

    DestroyWindow(parent);
    printf("%d failures\n", failures);
    return failures != 0;
}
