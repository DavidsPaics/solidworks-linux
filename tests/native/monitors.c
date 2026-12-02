/* monitors.exe - print the monitors Wine reports (per-monitor DPI aware coordinates).
 * Build: x86_64-w64-mingw32-gcc -O2 -o monitors.exe monitors.c -luser32 */
#include <windows.h>
#include <stdio.h>
static BOOL CALLBACK cb(HMONITOR m, HDC dc, LPRECT r, LPARAM lp)
{
    MONITORINFOEXA mi = { .cbSize = sizeof(mi) };
    GetMonitorInfoA(m, (MONITORINFO *)&mi);
    printf("%s rect (%ld,%ld)-(%ld,%ld)%s\n", mi.szDevice, mi.rcMonitor.left, mi.rcMonitor.top,
           mi.rcMonitor.right, mi.rcMonitor.bottom, (mi.dwFlags & MONITORINFOF_PRIMARY) ? " primary" : "");
    return TRUE;
}
int main(void)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    EnumDisplayMonitors(NULL, NULL, cb, 0);
    return 0;
}
