/*
 * modalfocus.exe: window manager activation of a window disabled by a modal dialog (patch 0037).
 *
 * With a modal dialog open (SOLIDWORKS: Save As, Open, Sheet Format...), alt-tab or a taskbar click
 * makes the window manager activate the main window, which the dialog has disabled. Windows then
 * activates the main window's last active popup, the dialog. Wine made the disabled main window
 * active and gave it the keyboard focus, so typing went nowhere until the dialog was clicked.
 *
 * Creates "swl-modal-owner", "swl-modal-other" and a modal dialog owned by the first, then waits
 * for tests/run-modal-focus.sh to activate "other" and then "owner" through the window manager.
 * Passes (exit 0) if the dialog, not the disabled owner, ends up active with the keyboard focus.
 *
 * "modalfocus.exe hidden-owner" (patch 0038): the dialog is owned by a hidden window that the
 * main window owns, as SOLIDWORKS' Save As and Open dialogs are. Windows keeps owned windows above
 * their owners transitively; the X11 transient-for hint must therefore name the visible main
 * window, or the WM lets the main window cover the dialog. The runner checks the X properties;
 * the program just keeps the dialog open for 8 seconds.
 *
 * "modalfocus.exe minimize-owned" (patch 0039): "swl-owned-tool", a window without a minimize box
 * owned by the main window, like SOLIDWORKS' Measure window, stays open for 12 seconds. KWin offers
 * a minimize button on every window; minimizing such a window left it hidden for good (no taskbar
 * entry, and Windows can't minimize it, so the program still thought it was shown). The runner
 * minimizes it and its owner through the window manager and checks the X WM_STATE.
 *
 * "modalfocus.exe hide-show" (patch 0040): the same owned window is hidden and shown again at once,
 * twice ("cycle 1", "cycle 2"). KWin removes _NET_WM_STATE after withdrawing a window; Wine took
 * that for a user request and dropped the skip-taskbar state, so the window appeared in the taskbar.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -o modalfocus.exe modalfocus.c -luser32
 */
#include <windows.h>
#include <stdio.h>

static HWND owner, other, edit;
static int phase, result = 2, hidden_mode;

static void describe(const char *when)
{
    char fg[64] = "", fo[64] = "";
    HWND f = GetForegroundWindow(), k;
    GUITHREADINFO info = {sizeof(info)};
    GetWindowTextA(f, fg, sizeof(fg));
    GetGUIThreadInfo(GetWindowThreadProcessId(f, NULL), &info);
    k = info.hwndFocus;
    GetClassNameA(k, fo, sizeof(fo));
    printf("%s: foreground %p \"%s\", focus %p [%s]\n", when, f, fg, k, fo);
    fflush(stdout);
}

static INT_PTR CALLBACK dialog_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_INITDIALOG:
        edit = GetDlgItem(dlg, 100);
        SetWindowTextA(dlg, "swl-modal-dialog");
        SetTimer(dlg, 1, 200, NULL);
        if (hidden_mode) SetTimer(dlg, 2, 8000, NULL);
        printf("ready\n");
        fflush(stdout);
        return TRUE;
    case WM_TIMER:
        if (hidden_mode)
        {
            if (wp == 2) { result = 0; EndDialog(dlg, 0); }
            return TRUE;
        }
        /* phase 0: wait for "other" to be activated, phase 1: wait for the owner activation to settle */
        if (phase == 0 && GetForegroundWindow() == other)
        {
            describe("other activated");
            phase = 1;
        }
        else if (phase >= 1 && ++phase > 20) /* 4 s after "other" became foreground */
        {
            HWND f = GetForegroundWindow();
            describe("after owner activation");
            if (f == dlg && GetFocus() == edit) result = 0;
            else if (f == owner) result = 1;
            printf(result ? "FAIL: the dialog is not active\n" : "ok: the dialog is active with the focus in its edit box\n");
            EndDialog(dlg, 0);
        }
        return TRUE;
    }
    return FALSE;
}

int main(int argc, char **argv)
{
    HWND dialog_owner;
    WNDCLASSA wc = {0, DefWindowProcA, 0, 0, GetModuleHandleA(NULL), 0, LoadCursorA(0, (LPCSTR)IDC_ARROW),
                    (HBRUSH)(COLOR_WINDOW + 1), 0, "swl_modal_test"};
    struct
    {
        DLGTEMPLATE t;
        WORD menu, cls, title;  /* 18 + 6 bytes: the item starts DWORD aligned */
        DLGITEMTEMPLATE item;
        WORD item_cls[2], item_title, item_data;
    } tmpl = {{WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER, 0, 1, 0, 0, 200, 60}};

    RegisterClassA(&wc);
    owner = CreateWindowA("swl_modal_test", "swl-modal-owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                          100, 100, 500, 350, 0, 0, 0, 0);
    if (argc > 1 && (!strcmp(argv[1], "minimize-owned") || !strcmp(argv[1], "hide-show")))
    {
        MSG msg;
        int cycle = 0, hide_show = !strcmp(argv[1], "hide-show");
        HWND tool = CreateWindowA("swl_modal_test", "swl-owned-tool", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                  200, 200, 300, 120, owner, 0, 0, 0);
        UINT_PTR end = SetTimer(NULL, 0, 12000, NULL), step = hide_show ? SetTimer(NULL, 0, 3000, NULL) : 0;
        printf("ready\n");
        fflush(stdout);
        while (GetMessageA(&msg, NULL, 0, 0))
        {
            if (msg.message == WM_TIMER && msg.wParam == end) break;
            if (msg.message == WM_TIMER && msg.wParam == step && cycle < 2)
            {
                ShowWindow(tool, SW_HIDE);
                ShowWindow(tool, SW_SHOWNA);
                printf("cycle %d\n", ++cycle);
                fflush(stdout);
                continue;
            }
            DispatchMessageA(&msg);
        }
        printf("owned window: visible %d, minimized %d\n", IsWindowVisible(tool), IsIconic(tool));
        DestroyWindow(tool);
        DestroyWindow(owner);
        return 0;
    }
    other = CreateWindowA("swl_modal_test", "swl-modal-other", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                          700, 100, 400, 300, 0, 0, 0, 0);
    tmpl.item.style = WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL;
    tmpl.item.x = 10; tmpl.item.y = 20; tmpl.item.cx = 180; tmpl.item.cy = 14; tmpl.item.id = 100;
    tmpl.item_cls[0] = 0xffff; tmpl.item_cls[1] = 0x0081; /* Edit */
    hidden_mode = argc > 1 && !strcmp(argv[1], "hidden-owner");
    dialog_owner = hidden_mode ? CreateWindowA("swl_modal_test", "swl-modal-hidden", WS_POPUP, 0, 0, 10, 10,
                                               owner, 0, 0, 0) : owner;
    DialogBoxIndirectParamA(GetModuleHandleA(NULL), &tmpl.t, dialog_owner, dialog_proc, 0);
    DestroyWindow(other);
    DestroyWindow(owner);
    return result;
}
