/* dlgctl.exe - drive Win32 dialogs (activation wizard, message boxes, ...) without the mouse.
 *
 *   dlgctl.exe list  <title substring>                 list the window's child controls
 *   dlgctl.exe click <title substring> <control text>  BM_CLICK a button / radio / check box
 *   dlgctl.exe settext <title substring> <index> <text>   WM_SETTEXT on the index-th Edit control
 *   dlgctl.exe text  <title substring>                 print the window's static/edit texts
 *   dlgctl.exe combo <title substring> <index> [item text]  list the index-th ComboBox's items
 *                                                      (current one marked *), or select an item
 *   dlgctl.exe clickat <title substring> <x> <y>       post a left click to the window under the point
 *                                                      (x, y relative to the top-level window's
 *                                                      top-left corner); no pointer is moved
 *   dlgctl.exe menu <title substring> [item text]      print the menu bar tree (ids), or post
 *                                                      WM_COMMAND for the first item matching;
 *                                                      with an owner-drawn menu bar, the popup
 *                                                      menu that is open is used instead
 *   dlgctl.exe close <title substring>                 post WM_CLOSE (like the title bar's X)
 *
 * The title match is a case-sensitive substring over visible top-level windows. Control text
 * matches ignoring '&' (mnemonics) and case. Exit code 0 on success, 1 if nothing matched.
 * Build: x86_64-w64-mingw32-gcc -O2 -municode -o dlgctl.exe dlgctl.c -luser32 */
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

static const WCHAR *want_title;
static HWND found;

static BOOL CALLBACK find_top(HWND hwnd, LPARAM lp)
{
    WCHAR t[512];
    if (!IsWindowVisible(hwnd)) return TRUE;
    GetWindowTextW(hwnd, t, 512);
    if (wcsstr(t, want_title)) { found = hwnd; return FALSE; }
    return TRUE;
}

static void strip_amp(const WCHAR *in, WCHAR *out, int n)
{
    int j = 0;
    for (int i = 0; in[i] && j < n - 1; i++) if (in[i] != '&') out[j++] = towlower(in[i]);
    out[j] = 0;
}

struct ctx { const WCHAR *cmd, *arg; int index, n; HWND hit; };

static BOOL CALLBACK each_child(HWND hwnd, LPARAM lp)
{
    struct ctx *c = (struct ctx *)lp;
    WCHAR cls[64], t[512], a[512], b[512];
    GetClassNameW(hwnd, cls, 64);
    GetWindowTextW(hwnd, t, 512);
    if (!wcscmp(c->cmd, L"list"))
    {
        RECT r; GetWindowRect(hwnd, &r);
        wprintf(L"%p %-14ls id %5d vis %d en %d chk %d [%ls]\n", hwnd, cls, GetDlgCtrlID(hwnd),
                IsWindowVisible(hwnd), IsWindowEnabled(hwnd),
                (int)SendMessageW(hwnd, BM_GETCHECK, 0, 0), t);
    }
    else if (!wcscmp(c->cmd, L"text"))
    {
        if (IsWindowVisible(hwnd) && t[0] && (!wcsicmp(cls, L"Static") || !wcsicmp(cls, L"Edit")))
            wprintf(L"%ls\n", t);
    }
    else if (!wcscmp(c->cmd, L"click"))
    {
        strip_amp(t, a, 512); strip_amp(c->arg, b, 512);
        if (!wcsicmp(cls, L"Button") && IsWindowVisible(hwnd) && wcsstr(a, b)) { c->hit = hwnd; return FALSE; }
    }
    else if (!wcscmp(c->cmd, L"settext"))
    {
        if (!wcsicmp(cls, L"Edit") && c->n++ == c->index) { c->hit = hwnd; return FALSE; }
    }
    else if (!wcscmp(c->cmd, L"combo"))
    {
        if (!wcsicmp(cls, L"ComboBox") && c->n++ == c->index) { c->hit = hwnd; return FALSE; }
    }
    return TRUE;
}

static UINT menu_hit;
static void walk_menu(HWND owner, HMENU m, int depth, const WCHAR *want)
{
    int n = GetMenuItemCount(m);
    for (int i = 0; i < n && !menu_hit; i++)
    {
        WCHAR t[256] = L"", a[256], b[256];
        MENUITEMINFOW mi = { sizeof(mi) };
        mi.fMask = MIIM_ID | MIIM_SUBMENU | MIIM_STRING | MIIM_STATE;
        mi.dwTypeData = t; mi.cch = 255;
        if (!GetMenuItemInfoW(m, i, TRUE, &mi)) continue;
        if (mi.hSubMenu)
        {
            /* many applications fill submenus only when they open */
            SendMessageW(owner, WM_INITMENUPOPUP, (WPARAM)mi.hSubMenu, MAKELPARAM(i, FALSE));
        }
        if (!want) wprintf(L"%*ls%ls%ls id %u%ls\n", depth * 2, L"", t, mi.hSubMenu ? L" >" : L"", mi.wID,
                           (mi.fState & MFS_CHECKED) ? L" [checked]" : L"");
        else if (!mi.hSubMenu && t[0])
        {
            strip_amp(t, a, 256); strip_amp(want, b, 256);
            WCHAR *tab = wcschr(a, '\t'); if (tab) *tab = 0;
            if (wcsstr(a, b)) { menu_hit = mi.wID; wprintf(L"matched '%ls' id %u\n", t, mi.wID); }
        }
        if (mi.hSubMenu) walk_menu(owner, mi.hSubMenu, depth + 1, want);
    }
}

int wmain(int argc, WCHAR **argv)
{
    struct ctx c = {0};
    if (argc < 3) { fwprintf(stderr, L"usage: dlgctl list|text|click|settext|combo|clickat|menu|close <title> [...]\n"); return 2; }
    /* physical pixels, like the X11 coordinates screenshots and xwin.sh use */
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    c.cmd = argv[1];
    want_title = argv[2];
    EnumWindows(find_top, 0);
    if (!found) { fwprintf(stderr, L"no visible window titled *%ls*\n", want_title); return 1; }
    if (!wcscmp(c.cmd, L"close")) { PostMessageW(found, WM_CLOSE, 0, 0); return 0; }
    if (!wcscmp(c.cmd, L"click") && argc > 3) c.arg = argv[3];
    if (!wcscmp(c.cmd, L"settext") && argc > 4) c.index = _wtoi(argv[3]);
    if (!wcscmp(c.cmd, L"clickat") && argc > 4)
    {
        RECT r; POINT pt; HWND h;
        GetWindowRect(found, &r);
        pt.x = r.left + _wtoi(argv[3]); pt.y = r.top + _wtoi(argv[4]);
        h = WindowFromPoint(pt);
        if (!h) { fwprintf(stderr, L"no window at %ld,%ld\n", pt.x, pt.y); return 1; }
        {
            WCHAR cls[64]; GetClassNameW(h, cls, 64);
            wprintf(L"clicking %p [%ls] at screen %ld,%ld\n", h, cls, pt.x, pt.y);
        }
        ScreenToClient(h, &pt);
        PostMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(pt.x, pt.y));
        PostMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(pt.x, pt.y));
        PostMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(pt.x, pt.y));
        return 0;
    }
    if (!wcscmp(c.cmd, L"menu"))
    {
        HMENU m = GetMenu(found);
        if (!m)
        {
            /* owner-drawn menu bars (SOLIDWORKS): use the popup menu that is open now, if any */
            HWND pop = FindWindowW(L"#32768", NULL);
            if (pop && IsWindowVisible(pop)) m = (HMENU)SendMessageW(pop, MN_GETHMENU, 0, 0);
        }
        if (!m) { fwprintf(stderr, L"window has no menu bar and no popup menu is open\n"); return 1; }
        walk_menu(found, m, 0, argc > 3 ? argv[3] : NULL);
        if (argc > 3)
        {
            if (!menu_hit) { fwprintf(stderr, L"no menu item matching '%ls'\n", argv[3]); return 1; }
            PostMessageW(found, WM_COMMAND, MAKEWPARAM(menu_hit, 0), 0);
        }
        return 0;
    }
    if (!wcscmp(c.cmd, L"combo") && argc > 3) { c.index = _wtoi(argv[3]); if (argc > 4) c.arg = argv[4]; }
    EnumChildWindows(found, each_child, (LPARAM)&c);
    if (!wcscmp(c.cmd, L"click"))
    {
        if (!c.hit) { fwprintf(stderr, L"no button matching '%ls'\n", c.arg); return 1; }
        /* BM_CLICK must be posted to a window of a thread with a message loop: SendMessage would
         * run the dialog's handlers inside this call; PostMessage keeps the dialog in control. */
        PostMessageW(c.hit, BM_CLICK, 0, 0);
    }
    if (!wcscmp(c.cmd, L"settext"))
    {
        if (!c.hit) { fwprintf(stderr, L"no edit control #%d\n", c.index); return 1; }
        SendMessageW(c.hit, WM_SETTEXT, 0, (LPARAM)argv[4]);
        /* tell the parent, as typing would */
        SendMessageW(GetParent(c.hit), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(c.hit), EN_CHANGE), (LPARAM)c.hit);
    }
    if (!wcscmp(c.cmd, L"combo"))
    {
        int n, cur, i, sel = -1;
        WCHAR item[512], a[512], b[512];
        if (!c.hit) { fwprintf(stderr, L"no combo box #%d\n", c.index); return 1; }
        n = SendMessageW(c.hit, CB_GETCOUNT, 0, 0);
        cur = SendMessageW(c.hit, CB_GETCURSEL, 0, 0);
        for (i = 0; i < n; i++)
        {
            if (SendMessageW(c.hit, CB_GETLBTEXTLEN, i, 0) >= 512) continue;
            SendMessageW(c.hit, CB_GETLBTEXT, i, (LPARAM)item);
            if (!c.arg) wprintf(L"%lc %d %ls\n", i == cur ? '*' : ' ', i, item);
            else { strip_amp(item, a, 512); strip_amp(c.arg, b, 512); if (sel < 0 && wcsstr(a, b)) sel = i; }
        }
        if (c.arg)
        {
            if (sel < 0) { fwprintf(stderr, L"no item matching '%ls'\n", c.arg); return 1; }
            SendMessageW(c.hit, CB_SETCURSEL, sel, 0);
            /* notify the dialog as a user selection would */
            SendMessageW(GetParent(c.hit), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(c.hit), CBN_SELCHANGE), (LPARAM)c.hit);
        }
    }
    return 0;
}
