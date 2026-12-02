/* winrecover.exe - bring back top-level windows that got lost after a display change
 * (e.g. monitors disconnecting while asleep): every visible, captioned top-level window whose
 * title contains the argument (default "SOLIDWORKS") is restored, moved to the primary monitor
 * and shown again (maximized windows are maximized again).
 * Build: x86_64-w64-mingw32-gcc -O2 -o winrecover.exe winrecover.c -luser32 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static const char *filter = "SOLIDWORKS";

static BOOL CALLBACK cb(HWND hwnd, LPARAM lp)
{
    char text[256] = "";
    MONITORINFO mi = { sizeof(mi) };
    HMONITOR primary = MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTOPRIMARY);
    BOOL zoomed;

    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) return TRUE;
    GetWindowTextA(hwnd, text, sizeof(text));
    if (!strstr(text, filter)) return TRUE;
    GetMonitorInfoA(primary, &mi);
    zoomed = IsZoomed(hwnd);
    printf("recovering %p %s%s\n", hwnd, text, zoomed ? " (maximized)" : "");
    ShowWindow(hwnd, SW_HIDE);
    if (zoomed) ShowWindow(hwnd, SW_RESTORE);
    SetWindowPos(hwnd, NULL, mi.rcWork.left + 50, mi.rcWork.top + 50, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(hwnd, zoomed ? SW_SHOWMAXIMIZED : SW_SHOW);
    SetForegroundWindow(hwnd);
    return TRUE;
}

int main(int argc, char **argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc > 1) filter = argv[1];
    /* re-apply the registry display settings: makes Wine re-read the monitor layout */
    printf("display reset: %ld\n", ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL));
    Sleep(1000);
    EnumWindows(cb, 0);
    return 0;
}
