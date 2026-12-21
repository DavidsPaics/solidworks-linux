/* winrecover.exe - bring back windows that got lost after a display change.
 * Recover visible captioned windows whose root owner's title contains the argument
 * (default "SOLIDWORKS"), including modal dialogs owned by those windows. Unowned top-level
 * windows with a minimize box or sizing frame count too: SOLIDWORKS draws its own title bar.
 * Build: x86_64-w64-mingw32-gcc -O2 -o winrecover.exe winrecover.c -luser32 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

struct recovery {
    const char *filter;
    RECT work_area;
    HWND foreground;
    BOOL owned;
    BOOL failed;
    unsigned int count;
};

static BOOL CALLBACK cb(HWND hwnd, LPARAM lp)
{
    struct recovery *recovery = (struct recovery *)lp;
    char text[256] = "";
    RECT rect;
    const RECT *work_area = &recovery->work_area;
    HWND owner = GetAncestor(hwnd, GA_ROOTOWNER);
    BOOL zoomed, moved = FALSE;
    LONG x, y;

    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);

    if (!owner || !IsWindowVisible(hwnd)) return TRUE;
    if ((style & WS_CAPTION) != WS_CAPTION && !(owner == hwnd && (style & (WS_THICKFRAME | WS_MINIMIZEBOX)))) return TRUE;
    if ((owner == hwnd && recovery->owned) || (owner != hwnd && !recovery->owned)) return TRUE;
    if (!GetWindowTextA(owner, text, sizeof(text)) || !strstr(text, recovery->filter)) return TRUE;
    if (owner != hwnd && !GetWindowTextA(hwnd, text, sizeof(text))) text[0] = '\0';

    /* ShowWindow and SetWindowPos send synchronous messages to the window. */
    if (!SendMessageTimeoutW(hwnd, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 800, NULL)) {
        fprintf(stderr, "window did not respond: %p %s\n", hwnd, text);
        recovery->failed = TRUE;
        return TRUE;
    }

    /* Wine does not expose the restore-to-maximized flag across processes. */
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    zoomed = IsZoomed(hwnd);
    if (zoomed) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    /* Hiding and showing remaps windows that Wine's display driver misplaced. */
    ShowWindow(hwnd, SW_HIDE);
    if (GetWindowRect(hwnd, &rect)) {
        x = work_area->right - work_area->left - (rect.right - rect.left);
        y = work_area->bottom - work_area->top - (rect.bottom - rect.top);
        x = work_area->left + max(0, min(50, x));
        y = work_area->top + max(0, min(50, y));
        moved = SetWindowPos(hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    ShowWindow(hwnd, zoomed ? SW_SHOWMAXIMIZED : SW_SHOWNOACTIVATE);
    if (!moved) {
        fprintf(stderr, "could not move %p %s\n", hwnd, text);
        recovery->failed = TRUE;
        return TRUE;
    }

    printf("recovered %p %s%s\n", hwnd, text, zoomed ? " (maximized)" : "");
    recovery->count++;
    /* Prefer a visible, enabled dialog to its owner when restoring focus. */
    if (IsWindowEnabled(hwnd) && (!recovery->foreground ||
        (recovery->owned && GetAncestor(recovery->foreground, GA_ROOTOWNER) == recovery->foreground)))
        recovery->foreground = hwnd;
    return TRUE;
}

int main(int argc, char **argv)
{
    struct recovery recovery = { .filter = argc > 1 ? argv[1] : "SOLIDWORKS" };
    MONITORINFO monitor = { .cbSize = sizeof(monitor) };
    HMONITOR primary;

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    primary = MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTOPRIMARY);
    if (!GetMonitorInfoA(primary, &monitor)) {
        fprintf(stderr, "could not determine the primary monitor work area\n");
        return 1;
    }

    recovery.work_area = monitor.rcWork;
    if (!EnumWindows(cb, (LPARAM)&recovery)) recovery.failed = TRUE;
    /* A dialog can move when its owner is shown again, so move owned windows last. */
    recovery.owned = TRUE;
    if (!EnumWindows(cb, (LPARAM)&recovery)) recovery.failed = TRUE;

    if (recovery.foreground) SetForegroundWindow(recovery.foreground);
    if (!recovery.count && !recovery.failed)
        fprintf(stderr, "no visible captioned or resizable windows found for %s\n", recovery.filter);
    return recovery.failed || !recovery.count;
}
