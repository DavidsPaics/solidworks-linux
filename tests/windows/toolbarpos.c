/*
 * toolbarpos.exe: where does a toolbar with CCS_NOPARENTALIGN end up after each message?
 *
 * SOLIDWORKS' Measure dialog creates its toolbar at y = -12, 38 pixels high. On Windows it ends up at
 * y = -2, 32 pixels high; with Wine it stays at y = -12 (issue #55). This program creates toolbars the same
 * way, with different start positions, heights and styles, and prints the position after each step, and the
 * SetWindowPos calls that the toolbar makes by itself. It does everything with both versions of the common
 * controls (5 and 6), shows no window and needs no mouse.
 *
 * Output: the console and toolbarpos.log in the current folder.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o toolbarpos.exe toolbarpos.c -lcomctl32 -lgdi32 -luser32
 */
#define _WIN32_WINNT 0x0600
#include <windows.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdarg.h>

static FILE *logfile;
static HWND parent, watched;
static BOOL logging;

static void say(const char *format, ...)
{
    char text[512];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    fputs(text, stdout);
    if (logfile) { fputs(text, logfile); fflush(logfile); }
}

/* The hook sees the messages before the toolbar does, also those during its creation. */
static LRESULT CALLBACK hook(int code, WPARAM wparam, LPARAM lparam)
{
    const CWPSTRUCT *msg = (const CWPSTRUCT *)lparam;
    char class[32];

    if (logging && code == HC_ACTION && msg->message == WM_WINDOWPOSCHANGING &&
        GetClassNameA(msg->hwnd, class, sizeof(class)) && !lstrcmpiA(class, TOOLBARCLASSNAMEA))
    {
        const WINDOWPOS *pos = (const WINDOWPOS *)msg->lParam;
        say("        SetWindowPos %d,%d %dx%d flags %#x%s%s\n", pos->x, pos->y, pos->cx, pos->cy, pos->flags,
            pos->flags & SWP_NOMOVE ? " NOMOVE" : "", pos->flags & SWP_NOSIZE ? " NOSIZE" : "");
    }
    return CallNextHookEx(NULL, code, wparam, lparam);
}

static void show(const char *step)
{
    RECT rect, client;

    GetWindowRect(watched, &rect);
    GetClientRect(watched, &client);
    MapWindowPoints(NULL, parent, (POINT *)&rect, 2);
    say("    %-28s y %4ld to %4ld  height %3ld  x %ld width %ld  client height %ld  button %ux%u\n", step,
        rect.top, rect.bottom, rect.bottom - rect.top, rect.left, rect.right - rect.left, client.bottom,
        LOWORD(SendMessageA(watched, TB_GETBUTTONSIZE, 0, 0)), HIWORD(SendMessageA(watched, TB_GETBUTTONSIZE, 0, 0)));
}

static TBBUTTON buttons[9];

static HIMAGELIST create_images(void)
{
    HIMAGELIST images = ImageList_Create(20, 20, ILC_COLOR32, 9, 1);
    BITMAPINFO info = {0};
    HBITMAP bitmap;
    void *bits;

    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = 180;
    info.bmiHeader.biHeight = 20;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    ImageList_Add(images, bitmap, NULL);
    DeleteObject(bitmap);
    return images;
}

static void run(const char *name, DWORD style, int y, int height)
{
    HIMAGELIST images = create_images();

    say("\n  %s (style %#lx), created at y %d, height %d\n", name, style, y, height);
    logging = TRUE;
    parent = CreateWindowExA(0, "swl_tbpos", "toolbarpos", WS_POPUP, 50, 50, 205, 172, NULL, NULL,
                             GetModuleHandleA(NULL), NULL);
    watched = CreateWindowExA(0, TOOLBARCLASSNAMEA, NULL, WS_CHILD | WS_VISIBLE | style, 0, y, 276, height,
                              parent, (HMENU)7989, GetModuleHandleA(NULL), NULL);
    show("created");
    SendMessageA(watched, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    show("TB_BUTTONSTRUCTSIZE");
    SendMessageA(watched, TB_SETIMAGELIST, 0, (LPARAM)images);
    show("TB_SETIMAGELIST 20x20");
    SendMessageA(watched, TB_ADDBUTTONSA, 4, (LPARAM)buttons);
    show("TB_ADDBUTTONS 4");
    SendMessageA(watched, TB_ADDBUTTONSA, 5, (LPARAM)(buttons + 4));
    show("TB_ADDBUTTONS 5 more");
    SendMessageA(watched, TB_SETBUTTONSIZE, 0, MAKELPARAM(27, 26));
    show("TB_SETBUTTONSIZE 27x26");
    SendMessageA(watched, TB_AUTOSIZE, 0, 0);
    show("TB_AUTOSIZE");
    SendMessageA(watched, TB_AUTOSIZE, 0, 0);
    show("TB_AUTOSIZE again");
    MoveWindow(parent, 50, 50, 406, 40, TRUE);
    show("parent resized");
    SendMessageA(watched, TB_AUTOSIZE, 0, 0);
    show("TB_AUTOSIZE");
    MoveWindow(watched, 0, y, 276, height, TRUE);
    show("moved back to the start");
    SendMessageA(watched, TB_AUTOSIZE, 0, 0);
    show("TB_AUTOSIZE");
    logging = FALSE;
    DestroyWindow(parent);
    ImageList_Destroy(images);
}

/* The messages that SOLIDWORKS 2026 sends to the toolbar (id 7989) of the Measure dialog, from a Wine trace. */
static void run_measure(void)
{
    HIMAGELIST images = create_images();
    int i;

    say("\n  the messages of SOLIDWORKS' Measure dialog\n");
    logging = TRUE;
    parent = CreateWindowExA(0, "swl_tbpos", "toolbarpos", WS_POPUP, 50, 50, 205, 172, NULL, NULL,
                             GetModuleHandleA(NULL), NULL);
    watched = CreateWindowExA(0, TOOLBARCLASSNAMEA, NULL, WS_CHILD | WS_VISIBLE | CCS_TOP | CCS_NOPARENTALIGN,
                              0, -12, 276, 38, parent, (HMENU)7989, GetModuleHandleA(NULL), NULL);
    SendMessageA(watched, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    show("created");
    for (i = 0; i < 9; i++) SendMessageA(watched, TB_ADDBUTTONSA, 1, (LPARAM)(buttons + i));
    show("9 times TB_ADDBUTTONS 1");
    SendMessageA(watched, TB_SETIMAGELIST, 0, (LPARAM)images);
    SendMessageA(watched, TB_SETDISABLEDIMAGELIST, 0, (LPARAM)images);
    SendMessageA(watched, TB_SETBUTTONSIZE, 0, MAKELPARAM(26, 26));
    show("images, TB_SETBUTTONSIZE");
    SendMessageA(watched, TB_AUTOSIZE, 0, 0);
    show("TB_AUTOSIZE");
    for (i = 8; i >= 0; i--) SendMessageA(watched, TB_DELETEBUTTON, i, 0);
    show("9 times TB_DELETEBUTTON");
    SendMessageA(watched, TB_ADDBUTTONSA, 9, (LPARAM)buttons);
    show("TB_ADDBUTTONS 9");
    SetWindowLongA(watched, GWL_STYLE, GetWindowLongA(watched, GWL_STYLE) | TBSTYLE_FLAT);
    show("style TBSTYLE_FLAT added");
    SendMessageA(watched, TB_SETEXTENDEDSTYLE, 0, TBSTYLE_EX_DRAWDDARROWS);
    show("TB_SETEXTENDEDSTYLE 1");

    say("    other messages:\n");
    SendMessageA(watched, TB_SETEXTENDEDSTYLE, 0, TBSTYLE_EX_DRAWDDARROWS);
    show("TB_SETEXTENDEDSTYLE the same");
    SetWindowPos(watched, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    show("SetWindowPos without change");
    SetWindowPos(watched, NULL, 40, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    show("moved to 40,0");
    SetWindowPos(watched, NULL, 0, 0, 290, 32, SWP_NOMOVE | SWP_NOZORDER);
    show("made 290 wide");
    SendMessageA(watched, TB_INSERTBUTTONA, 0, (LPARAM)buttons);
    show("TB_INSERTBUTTON");
    SendMessageA(watched, TB_MOVEBUTTON, 0, 3);
    show("TB_MOVEBUTTON");
    SendMessageA(watched, TB_SETSTYLE, 0, SendMessageA(watched, TB_GETSTYLE, 0, 0) | TBSTYLE_TOOLTIPS);
    show("TB_SETSTYLE TBSTYLE_TOOLTIPS");
    SetWindowLongA(watched, GWL_STYLE, GetWindowLongA(watched, GWL_STYLE) | CCS_ADJUSTABLE);
    show("style CCS_ADJUSTABLE added");
    SendMessageA(watched, WM_SETFONT, (WPARAM)GetStockObject(SYSTEM_FONT), TRUE);
    show("WM_SETFONT");
    SendMessageA(watched, TB_SETPADDING, 0, MAKELPARAM(12, 12));
    show("TB_SETPADDING 12x12");
    ShowWindow(watched, SW_HIDE);
    ShowWindow(watched, SW_SHOWNA);
    show("hidden and shown");
    logging = FALSE;
    DestroyWindow(parent);
    ImageList_Destroy(images);
}

static void run_all(void)
{
    static const struct { const char *name; DWORD style; } styles[] =
    {
        {"like Measure: CCS_TOP | CCS_NOPARENTALIGN", TBSTYLE_FLAT | CCS_TOP | CCS_NOPARENTALIGN},
        {"the same with CCS_NODIVIDER", TBSTYLE_FLAT | CCS_TOP | CCS_NOPARENTALIGN | CCS_NODIVIDER},
        {"CCS_NOMOVEY | CCS_NOPARENTALIGN", TBSTYLE_FLAT | CCS_NOMOVEY | CCS_NOPARENTALIGN},
        {"CCS_BOTTOM | CCS_NOPARENTALIGN", TBSTYLE_FLAT | CCS_BOTTOM | CCS_NOPARENTALIGN},
        {"CCS_TOP only", TBSTYLE_FLAT | CCS_TOP},
    };
    DLLVERSIONINFO version = {0};
    DLLGETVERSIONPROC get_version;
    HMODULE module = NULL;
    char path[MAX_PATH] = "";
    unsigned int i;
    HWND toolbar;

    /* ask the library that really owns the toolbar class */
    LoadLibraryA("comctl32.dll");
    toolbar = CreateWindowExW(0, TOOLBARCLASSNAMEW, NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (const WCHAR *)GetClassLongPtrW(toolbar, GCLP_WNDPROC), &module);
    DestroyWindow(toolbar);
    version.cbSize = sizeof(version);
    get_version = (DLLGETVERSIONPROC)(void *)GetProcAddress(module, "DllGetVersion");
    if (get_version) get_version(&version);
    GetModuleFileNameA(module, path, sizeof(path));
    say("\n=== common controls %lu.%lu.%lu\n", version.dwMajorVersion, version.dwMinorVersion, version.dwBuildNumber);
    say("    %s\n", path);

    run_measure();

    /* the start height decides whether the bottom edge is kept, the start position whether it matters */
    run(styles[0].name, styles[0].style, -12, 38);
    run(styles[0].name, styles[0].style, -12, 28);
    run(styles[0].name, styles[0].style, -12, 22);
    run(styles[0].name, styles[0].style, -12, 60);
    run(styles[0].name, styles[0].style, 20, 38);
    for (i = 1; i < sizeof(styles) / sizeof(styles[0]); i++) run(styles[i].name, styles[i].style, -12, 38);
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
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_BAR_CLASSES};
    WNDCLASSA class = {0, DefWindowProcA, 0, 0, GetModuleHandleA(NULL), 0, 0, NULL, 0, "swl_tbpos"};
    HANDLE context;
    ULONG_PTR cookie;
    HDC dc;
    int i;

    logfile = fopen("toolbarpos.log", "w");
    for (i = 0; i < 9; i++)
    {
        buttons[i].iBitmap = i;
        buttons[i].idCommand = 101 + i;
        buttons[i].fsState = TBSTATE_ENABLED;
    }
    dc = GetDC(NULL);
    say("dpi %d, SM_CYEDGE %d, SM_CYBORDER %d\n", GetDeviceCaps(dc, LOGPIXELSY), GetSystemMetrics(SM_CYEDGE),
        GetSystemMetrics(SM_CYBORDER));
    ReleaseDC(NULL, dc);
    RegisterClassA(&class);
    SetWindowsHookExA(WH_CALLWNDPROC, hook, NULL, GetCurrentThreadId());

    InitCommonControlsEx(&icc);
    run_all();

    context = version6_context();
    if (context == INVALID_HANDLE_VALUE || !ActivateActCtx(context, &cookie))
    {
        say("\nversion 6 is not available: error %lu\n", GetLastError());
        return 1;
    }
    run_all();
    DeactivateActCtx(0, cookie);
    return 0;
}
