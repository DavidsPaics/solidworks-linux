/*
 * tipclick.exe: what does a mouse click do to a tooltip that is about to appear?
 *
 * In SOLIDWORKS with Wine, a quick right-click on a tree item could show the item's tooltip over the context menu
 * (issue #56). This program gives mouse messages to a tooltip control and prints when the tooltip appears and
 * disappears, in milliseconds after the mouse entered the tool. It tries common controls 5.82 and 6.
 *
 * It opens a small window, puts the pointer on it and needs about 20 seconds. Don't move the mouse meanwhile.
 * Output: the console and tipclick.log in the current folder.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o tipclick.exe tipclick.c -lcomctl32 -luser32
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdarg.h>

static FILE *logfile;
static HWND window;

static void say(const char *format, ...)
{
    char text[512];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    fputs(text, stdout);
    fflush(stdout);
    if (logfile) { fputs(text, logfile); fflush(logfile); }
}

/* a step: at this time, relay this message */
struct step { int time; UINT message; };

static void trial(const char *name, const struct step *steps, int count, int duration)
{
    HWND tip = CreateWindowExA(WS_EX_TOPMOST, TOOLTIPS_CLASSA, NULL, WS_POPUP | TTS_ALWAYSTIP, 0, 0, 0, 0, window, NULL, NULL, NULL);
    TTTOOLINFOA tool = {TTTOOLINFOA_V1_SIZE, 0, window, 1};
    POINT center = {150, 60}, screen = center;
    BOOL visible = FALSE;
    DWORD start;
    int next = 0;
    MSG msg;

    GetClientRect(window, &tool.rect);
    tool.lpszText = (char *)"tooltip";
    SendMessageA(tip, TTM_ADDTOOLA, 0, (LPARAM)&tool);
    ClientToScreen(window, &screen);
    SetCursorPos(screen.x, screen.y);
    say("  %-62s", name);
    start = GetTickCount();
    while ((int)(GetTickCount() - start) < duration)
    {
        int now = GetTickCount() - start;

        if (next < count && now >= steps[next].time)
        {
            MSG relay = {window, steps[next].message, 0, MAKELPARAM(center.x, center.y), GetTickCount(), screen};

            SendMessageA(tip, TTM_RELAYEVENT, 0, (LPARAM)&relay);
            next++;
        }
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        if (IsWindowVisible(tip) != visible)
        {
            visible = !visible;
            say(" %s %d", visible ? "shown" : "hidden", now);
        }
        Sleep(5);
    }
    say("%s\n", visible ? " (still visible)" : " (not visible)");
    DestroyWindow(tip);
}

#define TRIAL(name, duration, ...) \
    do { static const struct step steps[] = {__VA_ARGS__}; trial(name, steps, ARRAYSIZE(steps), duration); } while (0)

static void run(const char *version)
{
    say("\ncommon controls %s, double-click time %u ms\n", version, GetDoubleClickTime());
    TRIAL("move", 1300, {0, WM_MOUSEMOVE});
    TRIAL("move, right button down at 250", 1300, {0, WM_MOUSEMOVE}, {250, WM_RBUTTONDOWN});
    TRIAL("move, left button down at 250", 1300, {0, WM_MOUSEMOVE}, {250, WM_LBUTTONDOWN});
    TRIAL("move, right button up at 250", 1300, {0, WM_MOUSEMOVE}, {250, WM_RBUTTONUP});
    TRIAL("move, right down at 250, move at 300", 1300, {0, WM_MOUSEMOVE}, {250, WM_RBUTTONDOWN}, {300, WM_MOUSEMOVE});
    TRIAL("move, right down at 250, up at 300, move at 350", 1400, {0, WM_MOUSEMOVE}, {250, WM_RBUTTONDOWN},
          {300, WM_RBUTTONUP}, {350, WM_MOUSEMOVE});
    TRIAL("move, shown, right down at 800", 1700, {0, WM_MOUSEMOVE}, {800, WM_RBUTTONDOWN});
    TRIAL("move, shown, right down at 800, up at 850, move at 900", 1900, {0, WM_MOUSEMOVE}, {800, WM_RBUTTONDOWN},
          {850, WM_RBUTTONUP}, {900, WM_MOUSEMOVE});
}

/* Version 6 is chosen by a manifest; a temporary file avoids a second program. */
static HANDLE version6_context(void)
{
    static const char manifest[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\"><dependency><dependentAssembly>"
        "<assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" version=\"6.0.0.0\" "
        "processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
        "</dependentAssembly></dependency></assembly>\n";
    ACTCTXA context = {0};
    char folder[MAX_PATH], path[MAX_PATH];
    HANDLE file, handle;
    DWORD written;

    GetTempPathA(sizeof(folder), folder);
    if (!GetTempFileNameA(folder, "tbp", 0, path)) return INVALID_HANDLE_VALUE;
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, manifest, sizeof(manifest) - 1, &written, NULL);
    CloseHandle(file);
    context.cbSize = sizeof(context);
    context.lpSource = path;
    handle = CreateActCtxA(&context);
    DeleteFileA(path);
    return handle;
}

int main(void)
{
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_WIN95_CLASSES};
    WNDCLASSA class = {0, DefWindowProcA, 0, 0, GetModuleHandleA(NULL), 0, LoadCursorA(NULL, (LPCSTR)IDC_ARROW),
                       (HBRUSH)(COLOR_BTNFACE + 1), 0, "swl_tipclick"};
    HANDLE context;
    ULONG_PTR cookie;
    POINT old;

    logfile = fopen("tipclick.log", "w");
    GetCursorPos(&old);
    InitCommonControlsEx(&icc);
    RegisterClassA(&class);
    window = CreateWindowExA(WS_EX_TOPMOST, "swl_tipclick", "tipclick", WS_POPUPWINDOW | WS_CAPTION | WS_VISIBLE,
                             300, 300, 320, 160, NULL, NULL, class.hInstance, NULL);
    SetForegroundWindow(window);
    run("5.82");
    context = version6_context();
    if (context == INVALID_HANDLE_VALUE || !ActivateActCtx(context, &cookie))
        say("\nversion 6 is not available: error %lu\n", GetLastError());
    else
    {
        InitCommonControlsEx(&icc);
        run("6");
        DeactivateActCtx(0, cookie);
    }
    SetCursorPos(old.x, old.y);
    return 0;
}
