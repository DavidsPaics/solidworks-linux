/* The width of message boxes. Windows gives a box at most 278 dialog units and wraps the text. A box that would
 * then be taller than the screen may take 5/8, 3/4 or 7/8 of the screen's width. Words that are too long are broken.
 * The boxes appear on a desktop of their own that is never shown.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_message_box_size.exe test_message_box_size.c -lgdi32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static HDESK desk;
static HWND button;
static SIZE window;
static int limit, text_bottom, button_top, failed;

static void ok(int cond, const char *what)
{
    printf("%s %s\n", cond ? "ok    " : "NOT OK", what);
    if (!cond) failed = 1;
}

static BOOL CALLBACK find_child(HWND hwnd, LPARAM lparam)
{
    char name[40];
    RECT r;

    if (!(GetWindowLongA(hwnd, GWL_STYLE) & WS_VISIBLE)) return TRUE;
    GetClassNameA(hwnd, name, sizeof(name));
    GetWindowRect(hwnd, &r);
    if (!strcmp(name, "Button"))
    {
        button = hwnd;
        button_top = r.top;
    }
    else if (GetDlgCtrlID(hwnd) == 0xffff) text_bottom = r.bottom;
    return TRUE;
}

static BOOL CALLBACK find_box(HWND hwnd, LPARAM lparam)
{
    RECT r, units = {0, 0, 278, 0};
    char title[40];

    GetWindowTextA(hwnd, title, sizeof(title));
    if (strcmp(title, "swl message box")) return TRUE;
    Sleep(150);  /* let it finish its layout */
    GetWindowRect(hwnd, &r);
    window.cx = r.right - r.left;
    window.cy = r.bottom - r.top;
    MapDialogRect(hwnd, &units);
    limit = units.right;
    EnumChildWindows(hwnd, find_child, 0);
    PostMessageA(button, BM_CLICK, 0, 0);  /* its id is IDCANCEL on Windows, IDOK in Wine */
    *(BOOL *)lparam = TRUE;
    return FALSE;
}

static DWORD WINAPI measure(void *arg)
{
    BOOL found = FALSE;
    int i;

    SetThreadDesktop(desk);
    for (i = 0; i < 300 && !found; i++)
    {
        Sleep(20);
        EnumDesktopWindows(desk, find_box, (LPARAM)&found);
    }
    if (!found) { printf("NOT OK no message box appeared\n"); ExitProcess(1); }
    return 0;
}

static void box(const char *name, const char *text)
{
    HANDLE thread = CreateThread(NULL, 0, measure, NULL, 0, NULL);

    MessageBoxA(NULL, text, "swl message box", MB_ICONWARNING);
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    printf("       %s: %ldx%ld, narrow limit %d\n", name, window.cx, window.cy, limit);
    ok(text_bottom <= button_top, "the text ends above the button");
}

static DWORD WINAPI run(void *arg)
{
    static char text[60001];
    RECT work;
    int i, screen;

    SetThreadDesktop(desk);
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
    screen = work.right - work.left;

    box("two words", "two words");
    ok(window.cx < limit, "a short text gets a small box");

    for (i = 0; i < 100; i++) strcat(text, "word ");
    box("100 words", text);
    ok(window.cx <= limit && window.cx > limit * 3 / 4, "a longer text wraps at the narrow limit");

    memset(text, 'x', 900);
    text[900] = 0;
    box("one long word", text);
    ok(window.cx <= limit, "a word that is too long is broken");

    /* add words until the box leaves the narrow width */
    window.cx = 0;
    text[0] = 0;
    for (i = 0; i < 20 && window.cx <= limit; i++)
    {
        int j, len = strlen(text);
        for (j = 0; j < 300; j++) { memcpy(text + len, "word ", 6); len += 5; }
        box("more words", text);
        ok(window.cy <= work.bottom - work.top, "the box fits the height of the screen");
    }
    ok(window.cx > limit && window.cx <= screen * 5 / 8, "a box that would be too tall takes 5/8 of the width");
    return 0;
}

int main(void)
{
    HANDLE thread;

    setvbuf(stdout, NULL, _IONBF, 0);
    SetProcessDPIAware();
    if (!(desk = CreateDesktopA("swl message box size", NULL, NULL, 0, GENERIC_ALL, NULL)))
    {
        printf("NOT OK no desktop: %lu\n", GetLastError());
        return 1;
    }
    thread = CreateThread(NULL, 0, run, NULL, 0, NULL);
    if (WaitForSingleObject(thread, 60000)) { printf("NOT OK it hangs\n"); return 1; }
    return failed;
}
