/*
 * toolbarsize.exe: TB_AUTOSIZE on a toolbar with CCS_NOPARENTALIGN.
 *
 * Common control styles: "CCS_NOPARENTALIGN: Prevents the control from automatically moving to the
 * top or bottom of the parent window. [...] If CCS_TOP or CCS_BOTTOM is also used, the height is
 * adjusted to the default, but the position and width remain the same." Wine made such a toolbar
 * as wide as its parent. SOLIDWORKS' Measure dialog creates its two toolbars like this, 276 and 52
 * pixels wide, while the dialog is still 205 pixels wide; both became 205 pixels wide, so the left
 * toolbar's last button was cut off and the right one (pin, expand) was laid out in the middle.
 *
 * The position does change on Windows: each layout moves the toolbar down by its divider, 2 pixels. Creation and
 * TB_AUTOSIZE change the height here and so take two layouts each: -12 becomes -4. Adding buttons is no layout.
 * tests/windows/toolbarpos.c shows each step; it was run on Windows.
 *
 * A toolbar without CCS_NOPARENTALIGN still spans its parent. Exit 0 if all checks pass.
 * Build: x86_64-w64-mingw32-gcc -O2 -o toolbarsize.exe toolbarsize.c -lcomctl32 -luser32
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>

static int failures;

static void check(int ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) failures++;
}

static HWND create_toolbar(HWND parent, DWORD style, int x, int y, int cx, int cy, RECT *rect)
{
    TBBUTTON buttons[3] = {{0, 101, TBSTATE_ENABLED}, {1, 102, TBSTATE_ENABLED}, {2, 103, TBSTATE_ENABLED}};
    HWND tb = CreateWindowExA(0, TOOLBARCLASSNAMEA, NULL, WS_CHILD | WS_VISIBLE | style, x, y, cx, cy,
                              parent, (HMENU)1, GetModuleHandleA(NULL), NULL);
    SendMessageA(tb, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    SendMessageA(tb, TB_ADDBUTTONSA, 3, (LPARAM)buttons);
    SendMessageA(tb, TB_SETBUTTONSIZE, 0, MAKELPARAM(26, 26));
    MoveWindow(parent, 50, 50, 500, 250, TRUE); /* the parent grows, like the Measure dialog */
    SendMessageA(tb, TB_AUTOSIZE, 0, 0);
    GetWindowRect(tb, rect);
    MapWindowPoints(NULL, parent, (POINT *)rect, 2);
    return tb;
}

int main(void)
{
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_BAR_CLASSES};
    WNDCLASSA wc = {0, DefWindowProcA, 0, 0, GetModuleHandleA(NULL), 0, 0, (HBRUSH)(COLOR_BTNFACE + 1), 0, "swl_tbsize"};
    RECT rect, client;
    HWND parent, tb;
    char text[160];

    InitCommonControlsEx(&icc);
    RegisterClassA(&wc);

    parent = CreateWindowA("swl_tbsize", "toolbarsize", WS_POPUP | WS_VISIBLE, 50, 50, 205, 172, 0, 0, 0, 0);
    tb = create_toolbar(parent, CCS_TOP | CCS_NOPARENTALIGN | TBSTYLE_FLAT, 0, -12, 276, 38, &rect);
    snprintf(text, sizeof(text), "CCS_TOP|CCS_NOPARENTALIGN keeps its width and moves down 4 times: (%ld,%ld)-(%ld,%ld), wanted (0,-4)-(276,...)",
             rect.left, rect.top, rect.right, rect.bottom);
    check(rect.left == 0 && rect.top == -4 && rect.right == 276, text);
    snprintf(text, sizeof(text), "its height is the default height: %ld, not the 38 it was created with", rect.bottom - rect.top);
    check(rect.bottom - rect.top != 38 && rect.bottom - rect.top >= 26, text);
    DestroyWindow(tb);
    DestroyWindow(parent);

    parent = CreateWindowA("swl_tbsize", "toolbarsize", WS_POPUP | WS_VISIBLE, 50, 50, 205, 172, 0, 0, 0, 0);
    tb = create_toolbar(parent, CCS_TOP | TBSTYLE_FLAT, 0, 30, 100, 38, &rect);
    GetClientRect(parent, &client);
    snprintf(text, sizeof(text), "CCS_TOP alone spans the parent: (%ld,%ld)-(%ld,%ld), parent width %ld",
             rect.left, rect.top, rect.right, rect.bottom, client.right);
    check(rect.left == 0 && rect.right == client.right, text);
    DestroyWindow(tb);
    DestroyWindow(parent);

    printf("%d failures\n", failures);
    return failures != 0;
}
