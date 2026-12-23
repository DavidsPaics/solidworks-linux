/*
 * tipclick.exe: what does a mouse click do to a tooltip that is about to appear?
 *
 * In SOLIDWORKS with Wine, a quick right-click on a tree item could show the item's tooltip over the context menu
 * (issue #56). This program gives mouse messages to a tooltip control and prints when the tooltip appears and
 * disappears, in milliseconds after the mouse entered the tool. It tries common controls 5.82 and 6.
 *
 * It opens a small window, puts the pointer on it and needs about 45 seconds, or 15 seconds as
 * "tipclick.exe menu" (only the part with open menus). Don't move the mouse meanwhile.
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
static BOOL menus_only;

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

/* a step: at this time, move the pointer to x and relay this message; the tool ends at x = 200 */
struct step { int time; UINT message; int x; };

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
    tool.rect.right = 200;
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
            int x = steps[next].x ? steps[next].x : center.x;
            MSG relay = {window, steps[next].message, 0, MAKELPARAM(x, center.y), GetTickCount(),
                         {screen.x + x - center.x, screen.y}};

            SetCursorPos(relay.pt.x, relay.pt.y);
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

/* SOLIDWORKS doesn't tell its tooltip about the click. It opens a context menu, and the tooltip's timer runs on.
 * A menu has its own message loop, so a timer watches the tooltip here. */
static HWND watched;
static BOOL watched_visible;
static DWORD watched_start;

static void CALLBACK watch(HWND hwnd, UINT message, UINT_PTR id, DWORD time)
{
    if (IsWindowVisible(watched) == watched_visible) return;
    watched_visible = !watched_visible;
    say(" %s %lu", watched_visible ? "shown" : "hidden", GetTickCount() - watched_start);
}

static void CALLBACK open_menu(HWND hwnd, UINT message, UINT_PTR id, DWORD time)
{
    HMENU menu = CreatePopupMenu();
    POINT pos;

    KillTimer(hwnd, id);
    AppendMenuA(menu, MF_STRING, 1, "First command of the menu");
    AppendMenuA(menu, MF_STRING, 2, "Second command of the menu");
    GetCursorPos(&pos);
    say(" menu opens %lu", GetTickCount() - watched_start);
    /* id 11: below the pointer, id 12: under the pointer */
    TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_TOPALIGN, id == 11 ? pos.x + 1 : pos.x - 20, id == 11 ? pos.y + 1 : pos.y - 10,
                   0, hwnd, NULL);
    say(" menu closed %lu", GetTickCount() - watched_start);
    DestroyMenu(menu);
}

static void CALLBACK close_menu(HWND hwnd, UINT message, UINT_PTR id, DWORD time)
{
    KillTimer(hwnd, id);
    EndMenu();
}

static void menu_trial(const char *name, UINT_PTR place, int open_time)
{
    HWND tip = CreateWindowExA(WS_EX_TOPMOST, TOOLTIPS_CLASSA, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                               0, 0, 0, 0, window, NULL, NULL, NULL);
    TTTOOLINFOA tool = {TTTOOLINFOA_V1_SIZE, 0, window, 1};
    POINT screen = {150, 60};
    MSG msg, relay = {window, WM_MOUSEMOVE, 0, MAKELPARAM(150, 60)};

    GetClientRect(window, &tool.rect);
    tool.lpszText = (char *)"tooltip";
    SendMessageA(tip, TTM_ADDTOOLA, 0, (LPARAM)&tool);
    ClientToScreen(window, &screen);
    SetCursorPos(screen.x, screen.y);
    say("  %-62s", name);
    watched = tip;
    watched_visible = FALSE;
    watched_start = GetTickCount();
    SetTimer(window, 10, 10, watch);
    SetTimer(window, place, open_time, open_menu);
    SetTimer(window, 13, 1300, close_menu);
    SendMessageA(tip, TTM_RELAYEVENT, 0, (LPARAM)&relay);
    while (GetTickCount() - watched_start < 1700)
    {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(5);
    }
    KillTimer(window, 10);
    say("%s\n", watched_visible ? " (still visible)" : " (not visible)");
    DestroyWindow(tip);
}

static void run(const char *version)
{
    say("\ncommon controls %s, double-click time %u ms\n", version, GetDoubleClickTime());
    if (!menus_only)
    {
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
        TRIAL("move, right down at 250, up at 300, move 8 px at 1000", 1700, {0, WM_MOUSEMOVE}, {250, WM_RBUTTONDOWN},
              {300, WM_RBUTTONUP}, {1000, WM_MOUSEMOVE, 158});
        TRIAL("move, right down at 250, up at 300, leave at 400, back at 600", 1400, {0, WM_MOUSEMOVE},
              {250, WM_RBUTTONDOWN}, {300, WM_RBUTTONUP}, {400, WM_MOUSEMOVE, 250}, {600, WM_MOUSEMOVE});
    }
    menu_trial("no click, menu beside the pointer at 250", 11, 250);
    menu_trial("no click, menu under the pointer at 250", 12, 250);
    menu_trial("no click, tooltip shown, menu beside the pointer at 800", 11, 800);
    menu_trial("no click, tooltip shown, menu under the pointer at 800", 12, 800);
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

int main(int argc, char **argv)
{
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_WIN95_CLASSES};
    WNDCLASSA class = {0, DefWindowProcA, 0, 0, GetModuleHandleA(NULL), 0, LoadCursorA(NULL, (LPCSTR)IDC_ARROW),
                       (HBRUSH)(COLOR_BTNFACE + 1), 0, "swl_tipclick"};
    HANDLE context;
    ULONG_PTR cookie;
    POINT old;

    menus_only = argc > 1 && !strcmp(argv[1], "menu");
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
