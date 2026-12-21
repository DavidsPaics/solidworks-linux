/* Start eDrawings and invalidate its first-run WebView2 host once the renderer exists.
 * Only windows belonging to the viewer process started here are considered.
 * The console subsystem keeps standard output and error connected to the launch log. */
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>

struct viewer
{
    DWORD pid;
    BOOL invalidated;
};

static BOOL CALLBACK repaint_webview(HWND window, LPARAM parameter)
{
    struct viewer *viewer = (struct viewer *)parameter;
    HWND host, renderer;
    WCHAR name[32];
    DWORD pid = 0;
    RECT rect;

    GetWindowThreadProcessId(window, &pid);
    if (pid != viewer->pid || !IsWindowVisible(window) || !GetClassNameW(window, name, 32) || wcscmp(name, L"#32770"))
        return TRUE;

    host = FindWindowExW(window, NULL, L"Chrome_WidgetWin_0", NULL);
    if (!host || !IsWindowVisible(host) || !GetClientRect(host, &rect) || IsRectEmpty(&rect)) return TRUE;
    renderer = FindWindowExW(host, NULL, L"Chrome_WidgetWin_1", NULL);
    if (!renderer || !IsWindowVisible(renderer) || !FindWindowExW(renderer, NULL, L"Chrome_RenderWidgetHostHWND", NULL))
        return TRUE;

    viewer->invalidated = RedrawWindow(host, NULL, NULL, RDW_INVALIDATE | RDW_NOCHILDREN);
    return !viewer->invalidated;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command, int show)
{
    STARTUPINFOW startup = { .cb = sizeof(startup) };
    PROCESS_INFORMATION process;
    struct viewer viewer;
    ULONGLONG deadline;
    DWORD status = 1;
    int argc, paints = 0;
    WCHAR **argv;

    (void)instance;
    (void)previous;
    (void)show;
    argv = CommandLineToArgvW(command, &argc);
    if (!argv || !argc || !*command)
    {
        fputs("Expected an eDrawings executable path\n", stderr);
        if (argv) LocalFree(argv);
        return 2;
    }
    if (!CreateProcessW(argv[0], command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &process))
    {
        fprintf(stderr, "Could not start eDrawings (Windows error %lu)\n", (unsigned long)GetLastError());
        LocalFree(argv);
        return 1;
    }
    LocalFree(argv);
    CloseHandle(process.hThread);

    /* A browser frame can arrive shortly after its window becomes visible. */
    viewer.pid = process.dwProcessId;
    deadline = GetTickCount64() + 30000;
    while (GetTickCount64() < deadline && WaitForSingleObject(process.hProcess, 1000) == WAIT_TIMEOUT)
    {
        viewer.invalidated = FALSE;
        EnumWindows(repaint_webview, (LPARAM)&viewer);
        if (viewer.invalidated && ++paints == 3) break;
    }
    if (WaitForSingleObject(process.hProcess, INFINITE) == WAIT_OBJECT_0)
        GetExitCodeProcess(process.hProcess, &status);
    CloseHandle(process.hProcess);
    return (int)status;
}
