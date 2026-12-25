/*
 * Letter keys in menus: which item does a letter choose, and does it run the item or only highlight it?
 *
 * The expected results are the output of Windows 11 (build 26300).
 *
 * Items: "-" in front = grayed, ">" = has a submenu, "o " = owner-drawn.
 * Keys: _ = Down, ! = Enter. Menu: 0 = popup menu, 1 = menu bar with Alt+T, 2 = menu bar with F10.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o menuletters.exe test_menu_letters.c
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

static HWND owner;
static char out[1200];
static const char *presses;
static int step;
static LRESULT answer;

static void add(const char *f, int a, int b)
{
    size_t n = strlen(out);
    snprintf(out + n, sizeof out - n, f, a, b);
}

static void press_next(void)
{
    char c = presses[step++];
    UINT vk = c == '_' ? VK_DOWN : c == '!' ? VK_RETURN : (UINT)c;
    LPARAM scan = MapVirtualKeyA(vk, 0) << 16;

    add(" %c:", c, 0);
    PostMessageA(owner, WM_KEYDOWN, vk, 1 | scan);
    PostMessageA(owner, WM_KEYUP, vk, 0xc0000001 | scan);
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m)
    {
    case WM_TIMER:
        if (presses[step]) press_next();
        else { add(" | still open", 0, 0); EndMenu(); }
        return 0;
    case WM_MENUCHAR:
        add(" [menuchar %#x type %#x]", LOWORD(w), HIWORD(w));
        return answer;
    case WM_MENUSELECT:
        if (HIWORD(w) != 0xffff) add(" [select %d %#x]", LOWORD(w), HIWORD(w));
        return 0;
    case WM_COMMAND:
        add(" [command %d]", LOWORD(w), 0);
        return 0;
    case WM_MEASUREITEM:
        ((MEASUREITEMSTRUCT *)l)->itemWidth = 80;
        ((MEASUREITEMSTRUCT *)l)->itemHeight = 18;
        return TRUE;
    case WM_DRAWITEM:
        return TRUE;
    }
    return DefWindowProcA(h, m, w, l);
}

static HMENU build(BOOL bar, const char *const *items)
{
    HMENU sub, menu = bar ? CreateMenu() : CreatePopupMenu();
    int i;

    for (i = 0; i < 4 && items[i]; i++)
    {
        const char *t = items[i];
        UINT flags = MF_STRING;

        if (*t == '-') { flags |= MF_GRAYED; t++; }
        if (*t == '>')
        {
            sub = CreatePopupMenu();
            AppendMenuA(sub, MF_STRING, 50 + i, "sub");
            AppendMenuA(menu, flags | MF_POPUP, (UINT_PTR)sub, t + 1);
        }
        else if (!strncmp(t, "o ", 2)) AppendMenuA(menu, flags | MF_OWNERDRAW, 10 + i, t + 2);
        else AppendMenuA(menu, flags, 10 + i, t);
    }
    return menu;
}

static const struct
{
    const char *keys;
    int bar;
    const char *items[4];
    int ret;
    const char *expect;
    LRESULT answer; /* to WM_MENUCHAR */
} tests[] =
{
    { "T", 0, { "a", "t one", "t two" }, 0, " T: [select 11 0x80] | still open" },
    { "TTT", 0, { "a", "t one", "t two" }, 0, " T: [select 11 0x80] T: [select 12 0x80] T: [select 11 0x80] | still open" },
    { "T", 0, { "a", "two", "&t one" }, 12, " T: [select 12 0x80]" },
    { "TT", 0, { "a", "&t one", "two", "three" }, 11, " T: [select 11 0x80] | closed after key 1" },
    { "T", 0, { "two", "-&t one" }, 0, " T:" },
    { "T", 0, { "a", "-&t one", "b" }, 0, " T:" },
    { "T", 0, { "a", "-two", "b" }, 0, " T:" },
    { "T", 0, { "&x two", "b" }, 0, " T: [menuchar 0x74 type 0x10] | still open" },
    { "TTT", 0, { "&t one", "-&t two", "&t three" }, 0, " T: [select 10 0x80] T: [select 12 0x80] T: [select 10 0x80] | still open" },
    { "T", 0, { "-&t one", ">&t two", "a" }, 0, " T: [select 1 0x90] [select 51 0x80] | still open" },
    { "T", 0, { "-&t one", "-&t two", "a" }, 0, " T:" },
    { "T", 0, { "&t one", "o &t two", "a" }, 10, " T: [select 10 0x80]" },
    { "T", 0, { "o &t one", "two", "a" }, 11, " T: [select 11 0x80]" },
    { "_T", 0, { "&t one", "&t two" }, 0, " _: [select 10 0x80] T: [select 11 0x80] | still open" },
    { "_T", 0, { "&t one", "a", "b" }, 10, " _: [select 10 0x80] T:" },
    { "T!", 0, { "a", ">&t one", "&t two" }, 0, " T: [select 1 0x90] !: [select 51 0x80] | still open" },
    { "TT!", 0, { "a", ">&t one", "&t two" }, 12, " T: [select 1 0x90] T: [select 12 0x80] !:" },
    { "T", 0, { "a && t", "b" }, 0, " T: [menuchar 0x74 type 0x10] | still open" },
    { "T", 0, { " two", "b" }, 10, " T: [select 10 0x80]" },
    { "", 1, { "&a", ">&t one", ">&t two" }, -1, " [select 1 0x90] | still open" },
    { "T", 1, { "&a", ">&t one", ">&t two" }, -1, " [select 1 0x90] T: [select 2 0x90] | still open" },
    { "!", 1, { "&a", ">&t one", ">&t two" }, -1, " [select 1 0x90] !: [select 51 0x80] | still open" },
    { "", 1, { "&a", ">&t one", "b" }, -1, " [select 1 0x90] [select 51 0x80] | still open" },
    { "", 1, { "&a", ">two", "b" }, -1, " [select 1 0x90] [select 51 0x80] | still open" },
    { "T", 2, { ">&a", ">&t one", ">&t two" }, -1, " [select 0 0x90] T: [select 1 0x90] | still open" },
    { "TT", 2, { ">&a", ">&t one", ">&t two" }, -1, " [select 0 0x90] T: [select 1 0x90] T: [select 2 0x90] | still open" },
    { "T", 2, { ">&a", ">&t one", "b" }, -1, " [select 0 0x90] T: [select 1 0x90] [select 51 0x80] | still open" },
    { "T", 2, { ">&a", "&t one", "b" }, -1, " [select 0 0x90] T: [select 11 0x80] [command 11]" },
    { "T", 2, { ">&a", "two", "b" }, -1, " [select 0 0x90] T: [select 11 0x80] [command 11]" },
    { "X", 0, { "a", "t one", "-t two" }, 0, " X: [menuchar 0x78 type 0x10]", MAKELRESULT(1, MNC_CLOSE) },
    { "X", 0, { "a", "t one", "-t two" }, 11, " X: [menuchar 0x78 type 0x10] [select 11 0x80]", MAKELRESULT(1, MNC_EXECUTE) },
    { "X", 0, { "a", "t one", "-t two" }, 0, " X: [menuchar 0x78 type 0x10] [select 11 0x80] | still open", MAKELRESULT(1, MNC_SELECT) },
    { "X", 0, { "a", "t one", "-t two" }, 0, " X: [menuchar 0x78 type 0x10] [select 12 0x81] | still open", MAKELRESULT(2, MNC_SELECT) },
    { "X", 0, { "a", "t one", "-t two" }, 0, " X: [menuchar 0x78 type 0x10] [select 12 0x81]", MAKELRESULT(2, MNC_EXECUTE) },
    { "X", 0, { "a", "t one", "-t two" }, 0, " X: [menuchar 0x78 type 0x10] | still open", MAKELRESULT(9, MNC_EXECUTE) },
};

int main(void)
{
    WNDCLASSA c = {0};
    int i, failed = 0;

    setvbuf(stdout, NULL, _IONBF, 0);
    c.lpfnWndProc = proc; c.lpszClassName = "menuletters"; RegisterClassA(&c);
    owner = CreateWindowA("menuletters", "menuletters", WS_OVERLAPPEDWINDOW, 100, 100, 300, 150, 0, 0, 0, 0);
    for (i = 0; i < (int)(sizeof(tests) / sizeof(tests[0])); i++)
    {
        const char *const *n = tests[i].items;
        int ret = -1, bar = tests[i].bar;
        BOOL ok;
        MSG msg;
        HMENU menu = build(bar != 0, n);

        step = 0; out[0] = 0; presses = tests[i].keys; answer = tests[i].answer;
        SetTimer(owner, 1, 60, NULL);
        if (bar)
        {
            SetMenu(owner, menu); ShowWindow(owner, SW_SHOW); SetForegroundWindow(owner); SetActiveWindow(owner);
            SendMessageA(owner, WM_SYSCOMMAND, SC_KEYMENU, bar == 1 ? 't' : 0);
        }
        else ret = TrackPopupMenu(menu, TPM_RETURNCMD, 500, 400, 0, owner, NULL);
        KillTimer(owner, 1);
        if (presses[step]) add(" | closed after key %d", step, 0);
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
        ok = ret == tests[i].ret && !strcmp(out, tests[i].expect);
        printf("%s %s%s, %s, %s; keys %s: %d%s\n", ok ? "ok  " : "FAIL", bar == 1 ? "menu bar, Alt+T: " : bar == 2 ? "menu bar, F10: " : "",
               n[0], n[1], n[2] ? n[2] : "", presses, ret, out);
        if (!ok) { printf("     expected %d%s\n", tests[i].ret, tests[i].expect); failed++; }
        if (bar) SetMenu(owner, NULL);
        DestroyMenu(menu);
    }
    printf("%d failures\n", failed);
    return failed != 0;
}
