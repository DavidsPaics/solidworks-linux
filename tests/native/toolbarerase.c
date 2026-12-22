/*
 * toolbarerase.exe: a toolbar's buttons must survive what its parent does to the DC while erasing
 * the toolbar's background.
 *
 * A themed (or TBSTYLE_TRANSPARENT) toolbar lets its parent paint its background: it sends the
 * parent WM_ERASEBKGND with its own DC. SOLIDWORKS' dialogs then select a clip region that
 * excludes their child windows and leave it selected; Wine drew the buttons with the same DC
 * afterwards, so they were all clipped away (the pin and expand buttons of the Measure dialog
 * never showed). Windows restores the DC. This test's parent behaves like SOLIDWORKS' dialog and
 * checks that the toolbar's button, a red image, is drawn. Uses comctl32 6 through an activation
 * context, so no manifest file is needed next to the program. Exit 0 if all checks pass.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -o toolbarerase.exe toolbarerase.c -lgdi32 -luser32
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>

static const char manifest[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\n"
    "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\""
    " version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
    "</dependentAssembly></dependency></assembly>\n";

static int failures, erases;

/* like SOLIDWORKS' dialog: paint the background with the child windows clipped out, keep the clip */
static LRESULT CALLBACK parent_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_ERASEBKGND)
    {
        HDC hdc = (HDC)wp;
        RECT client, child;
        POINT org;
        HRGN rgn, hole;

        GetClientRect(hwnd, &client);
        GetWindowOrgEx(hdc, &org);
        rgn = CreateRectRgnIndirect(&client);
        for (HWND c = GetWindow(hwnd, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
        {
            GetWindowRect(c, &child);
            MapWindowPoints(NULL, hwnd, (POINT *)&child, 2);
            hole = CreateRectRgnIndirect(&child);
            CombineRgn(rgn, rgn, hole, RGN_DIFF);
            DeleteObject(hole);
        }
        OffsetRgn(rgn, -org.x, -org.y); /* device coordinates of the DC we were given */
        SelectClipRgn(hdc, rgn);
        DeleteObject(rgn);
        FillRect(hdc, &client, GetSysColorBrush(COLOR_BTNFACE));
        erases++;
        return 1;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void run(const char *name, DWORD style)
{
    BOOL (WINAPI *pInitCommonControlsEx)(const INITCOMMONCONTROLSEX *);
    HIMAGELIST (WINAPI *pImageList_Create)(int, int, UINT, int, int);
    int (WINAPI *pImageList_Add)(HIMAGELIST, HBITMAP, HBITMAP);
    HMODULE comctl32 = GetModuleHandleA("comctl32.dll");
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_BAR_CLASSES};
    TBBUTTON button = {0, 101, TBSTATE_ENABLED};
    HWND parent, tb;
    HIMAGELIST il;
    HBITMAP red;
    HDC dc, mem;
    RECT item, fill = {0, 0, 20, 20};
    COLORREF pixel;
    MSG m;
    char text[200];

    pInitCommonControlsEx = (void *)GetProcAddress(comctl32, "InitCommonControlsEx");
    pImageList_Create = (void *)GetProcAddress(comctl32, "ImageList_Create");
    pImageList_Add = (void *)GetProcAddress(comctl32, "ImageList_Add");
    pInitCommonControlsEx(&icc);

    parent = CreateWindowA("swl_tberase", name, WS_OVERLAPPED | WS_CAPTION | WS_CLIPCHILDREN | WS_VISIBLE,
                           100, 100, 300, 120, 0, 0, 0, 0);
    tb = CreateWindowExA(0, TOOLBARCLASSNAMEA, NULL, WS_CHILD | WS_VISIBLE | style, 20, 10, 100, 40,
                         parent, (HMENU)1, GetModuleHandleA(NULL), NULL);
    SendMessageA(tb, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    il = pImageList_Create(20, 20, ILC_COLOR24, 1, 0);
    dc = GetDC(parent);
    mem = CreateCompatibleDC(dc);
    red = CreateCompatibleBitmap(dc, 20, 20);
    SelectObject(mem, red);
    FillRect(mem, &fill, GetStockObject(BLACK_BRUSH));
    SetBkColor(mem, RGB(255, 0, 0));
    ExtTextOutA(mem, 0, 0, ETO_OPAQUE, &fill, NULL, 0, NULL);
    DeleteDC(mem);
    ReleaseDC(parent, dc);
    pImageList_Add(il, red, NULL);
    SendMessageA(tb, TB_SETIMAGELIST, 0, (LPARAM)il);
    SendMessageA(tb, TB_ADDBUTTONSA, 1, (LPARAM)&button);
    SendMessageA(tb, TB_AUTOSIZE, 0, 0);

    erases = 0;
    InvalidateRect(tb, NULL, TRUE);
    UpdateWindow(tb);
    while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
    SendMessageA(tb, TB_GETITEMRECT, 0, (LPARAM)&item);
    dc = GetDC(tb);
    pixel = GetPixel(dc, (item.left + item.right) / 2, (item.top + item.bottom) / 2);
    ReleaseDC(tb, dc);
    if (!erases)
    {
        printf("skip: %s: the toolbar did not ask its parent to erase (not themed)\n", name);
    }
    else
    {
        snprintf(text, sizeof(text), "%s: the button is drawn after the parent erase: centre #%02X%02X%02X",
                 name, GetRValue(pixel), GetGValue(pixel), GetBValue(pixel));
        printf("%s: %s\n", pixel == RGB(255, 0, 0) ? "ok" : "FAIL", text);
        if (pixel != RGB(255, 0, 0)) failures++;
    }
    DestroyWindow(parent);
    DeleteObject(red);
}

int main(void)
{
    WNDCLASSA wc = {0, parent_proc, 0, 0, GetModuleHandleA(NULL), 0, LoadCursorA(0, (LPCSTR)IDC_ARROW), 0, 0, "swl_tberase"};
    char path[MAX_PATH];
    ACTCTXA ctx = {sizeof(ctx)};
    ULONG_PTR cookie;
    HANDLE actctx;
    DWORD written;
    HANDLE file;

    GetTempPathA(sizeof(path), path);
    lstrcatA(path, "swl-toolbarerase.manifest");
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, manifest, sizeof(manifest) - 1, &written, NULL);
    CloseHandle(file);
    ctx.lpSource = path;
    actctx = CreateActCtxA(&ctx);
    DeleteFileA(path);
    if (actctx == INVALID_HANDLE_VALUE || !ActivateActCtx(actctx, &cookie) || !LoadLibraryA("comctl32.dll"))
    {
        printf("FAIL: could not load comctl32 6\n");
        return 1;
    }
    RegisterClassA(&wc);
    run("themed flat toolbar (as SOLIDWORKS')", CCS_TOP | CCS_NOPARENTALIGN | TBSTYLE_FLAT);
    run("transparent toolbar", CCS_TOP | CCS_NOPARENTALIGN | TBSTYLE_FLAT | TBSTYLE_TRANSPARENT);
    printf("%d failures\n", failures);
    return failures != 0;
}
