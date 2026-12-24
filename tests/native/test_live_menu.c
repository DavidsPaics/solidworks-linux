/*
 * test_live_menu.exe: a menu on the screen follows a change of its items.
 *
 * The list under SOLIDWORKS' command search is a popup menu. While you type, SOLIDWORKS removes and changes its items
 * and does nothing else, so the menu itself must take its new size and draw the new items. Expected behaviour measured
 * on Windows 11, except for the submenu case. Needs no input; shows small menus. Exit 0 if all is right. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o test_live_menu.exe test_live_menu.c -luser32
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

enum scenario { PLAIN, OWNER_DRAWN, ALIGNED, LONG_MENU, SUBMENU, SCENARIOS };
static const char *const names[SCENARIOS] = {"plain", "owner-drawn", "bottom right", "250 items", "submenu"};

struct popup { RECT rect; int width, height; BOOL update; };

static HWND owner;
static HMENU menu;
static enum scenario scenario;
static int step, measured, drawn, selected, failures, checks;
static struct popup last;

static void ok(BOOL right, const char *what)
{
    checks++;
    if (right) return;
    failures++;
    printf("FAIL %s: %s\n", names[scenario], what);
}

static BOOL CALLBACK find_menu(HWND hwnd, LPARAM param)
{
    char class_name[16];

    GetClassNameA(hwnd, class_name, sizeof class_name);
    if (strcmp(class_name, "#32768") || !IsWindowVisible(hwnd)) return TRUE;
    if ((HMENU)SendMessageA(hwnd, MN_GETHMENU, 0, 0) != ((HMENU *)param)[0]) return TRUE;
    ((HWND *)param)[1] = hwnd;
    return FALSE;
}

static HWND menu_window(HMENU handle)
{
    HANDLE param[2] = {handle, NULL};

    EnumThreadWindows(GetCurrentThreadId(), find_menu, (LPARAM)param);
    return param[1];
}

static struct popup look(void)
{
    struct popup popup = {0};
    HWND hwnd = menu_window(menu);

    GetWindowRect(hwnd, &popup.rect);
    popup.width = popup.rect.right - popup.rect.left;
    popup.height = popup.rect.bottom - popup.rect.top;
    popup.update = GetUpdateRect(hwnd, NULL, FALSE);
    return popup;
}

/* Compare the menu with how it was: shorter (-1), as high (0) or higher (1); narrower, as wide or wider; 2: any */
static void expect(int height, int width, BOOL update, const char *what)
{
    struct popup now = look();
    char text[160];

    sprintf(text, "%s: %dx%d at %ld,%ld%s, before %dx%d at %ld,%ld", what, now.width, now.height, now.rect.left,
            now.rect.top, now.update ? "" : ", nothing to draw", last.width, last.height, last.rect.left, last.rect.top);
    ok((height == 2 || (now.height > last.height) - (now.height < last.height) == height) &&
       (width == 2 || (now.width > last.width) - (now.width < last.width) == width) &&
       now.rect.left == last.rect.left && now.rect.top == last.rect.top && now.update == update, text);
    last = now;
}

static void expect_count(int *count, int want, const char *what)
{
    char text[100];

    sprintf(text, "%s: %d, expected %d", what, *count, want);
    ok(*count == want, text);
    *count = 0;
}

static void add(UINT pos, UINT id, const char *text)
{
    MENUITEMINFOA info = {0};

    info.cbSize = sizeof info;
    info.fMask = MIIM_ID | MIIM_STRING | MIIM_FTYPE;
    info.fType = scenario == OWNER_DRAWN ? MFT_OWNERDRAW : MFT_STRING;
    info.wID = id;
    info.dwTypeData = (char *)text;
    InsertMenuItemA(menu, pos, TRUE, &info);
}

static void key(WPARAM vk)
{
    PostMessageA(owner, WM_KEYDOWN, vk, 1);
    PostMessageA(owner, WM_KEYUP, vk, 0xc0000001);
}

static void change_items(void)
{
    MENUITEMINFOA info = {0};
    BOOL own = scenario == OWNER_DRAWN;

    info.cbSize = sizeof info;
    switch (step++)
    {
    case 0:
        last = look();
        ok(last.height > 6, "the menu is not on the screen");
        measured = drawn = 0;
        DeleteMenu(menu, 4, MF_BYPOSITION);
        expect(-1, 0, TRUE, "last item deleted");
        expect_count(&measured, 0, "measured after a delete");
        break;
    case 1:
        expect(0, 0, FALSE, "a moment later");
        expect_count(&drawn, own ? 4 : 0, "drawn after a delete");
        add(1, 50, "a much longer text for this new item");
        expect(1, own ? 0 : 1, TRUE, "item inserted");
        expect_count(&measured, own ? 1 : 0, "measured after an insert");
        break;
    case 2:
        info.fMask = MIIM_STRING;
        info.dwTypeData = (char *)"an even longer text for an item that was there before";
        SetMenuItemInfoA(menu, 1, TRUE, &info);
        expect(0, own ? 0 : 1, TRUE, "text changed");
        expect_count(&measured, 0, "measured after a new text");
        break;
    case 3:
        expect(0, 0, FALSE, "a moment later");
        EnableMenuItem(menu, 3, MF_BYPOSITION | MF_GRAYED);
        expect(0, 0, TRUE, "item grayed");
        break;
    case 4:
        info.fMask = MIIM_STATE;
        info.fState = MFS_CHECKED;
        SetMenuItemInfoA(menu, 3, TRUE, &info);
        expect(0, 0, TRUE, "item checked with SetMenuItemInfo");
        key(VK_DOWN);
        key(VK_DOWN);
        break;
    case 5:
        expect_count(&selected, 50, "selected with Down twice");
        DeleteMenu(menu, 0, MF_BYPOSITION);
        expect(-1, 2, TRUE, "item before the selected one deleted");
        key(VK_DOWN);
        break;
    case 6:
        expect_count(&selected, 11, "selected with Down after that");
        DeleteMenu(menu, 1, MF_BYPOSITION);
        expect(-1, 2, TRUE, "selected item deleted");
        key(VK_DOWN);
        break;
    case 7:
        expect_count(&selected, 50, "selected with Down after that");
        while (GetMenuItemCount(menu)) DeleteMenu(menu, 0, MF_BYPOSITION);
        expect(-1, -1, TRUE, "all items deleted");
        ok(last.width == 6 && last.height == 6, "an empty menu is 6x6");
        add(0, 60, "one again");
        expect(1, 1, TRUE, "one item inserted");
        break;
    default:
        EndMenu();
    }
}

static void change_long_menu(void)
{
    int i;

    switch (step++)
    {
    case 0:
        last = look();
        while (GetMenuItemCount(menu) > 8) DeleteMenu(menu, GetMenuItemCount(menu) - 1, MF_BYPOSITION);
        expect(-1, 2, TRUE, "all but 8 deleted");
        break;
    case 1:
        for (i = 0; i < 100; i++) add(-1, 200 + i, "again");
        expect(1, 2, TRUE, "100 inserted");
        break;
    default:
        EndMenu();
    }
}

static void change_aligned_menu(void)
{
    switch (step++)
    {
    case 0:
        last = look();
        DeleteMenu(menu, 0, MF_BYPOSITION);
        expect(-1, 0, TRUE, "one deleted");
        break;
    case 1:
        add(1, 50, "a much longer text for this new item");
        expect(1, 1, TRUE, "one inserted");
        break;
    default:
        EndMenu();
    }
}

/* Not measured on Windows: the submenu of a removed item must not stay on the screen */
static void remove_open_submenu(void)
{
    static HMENU submenu;

    switch (step++)
    {
    case 0:
        submenu = CreatePopupMenu();
        AppendMenuA(submenu, MF_STRING, 70, "in the submenu");
        InsertMenuA(menu, 0, MF_BYPOSITION | MF_POPUP, (UINT_PTR)submenu, "submenu");
        key(VK_DOWN);
        key(VK_RIGHT);
        break;
    case 1:
        ok(menu_window(submenu) != NULL, "the submenu did not open");
        RemoveMenu(menu, 0, MF_BYPOSITION);
        ok(!menu_window(submenu), "the submenu stays after its item was removed");
        ok(menu_window(menu) != NULL, "the menu has closed");
        break;
    default:
        EndMenu();
        DestroyMenu(submenu);
    }
}

static LRESULT CALLBACK owner_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    switch (msg)
    {
    case WM_TIMER:
        if (scenario == LONG_MENU) change_long_menu();
        else if (scenario == ALIGNED) change_aligned_menu();
        else if (scenario == SUBMENU) remove_open_submenu();
        else change_items();
        return 0;
    case WM_MEASUREITEM:
        ((MEASUREITEMSTRUCT *)lparam)->itemWidth = 90;
        ((MEASUREITEMSTRUCT *)lparam)->itemHeight = 20;
        measured++;
        return TRUE;
    case WM_DRAWITEM:
        drawn++;
        return TRUE;
    case WM_MENUSELECT:
        if (HIWORD(wparam) != 0xffff) selected = LOWORD(wparam);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wparam, lparam);
}

int main(void)
{
    WNDCLASSA class = {0};
    char text[16];
    int i;

    class.lpfnWndProc = owner_proc;
    class.lpszClassName = "live menu";
    RegisterClassA(&class);
    owner = CreateWindowA("live menu", "", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    for (scenario = 0; scenario < SCENARIOS; scenario++)
    {
        step = measured = drawn = selected = 0;
        menu = CreatePopupMenu();
        for (i = 0; i < (scenario == LONG_MENU ? 250 : 5); i++)
        {
            sprintf(text, "item %d", i);
            add(-1, 10 + i, text);
        }
        SetTimer(owner, 1, 60, NULL);
        TrackPopupMenu(menu, TPM_RETURNCMD | (scenario == ALIGNED ? TPM_RIGHTALIGN | TPM_BOTTOMALIGN : 0), 400, 300, 0,
                       owner, NULL);
        KillTimer(owner, 1);
        DestroyMenu(menu);
        printf("%s: %d checks, %d failures so far\n", names[scenario], checks, failures);
    }
    return failures != 0;
}
