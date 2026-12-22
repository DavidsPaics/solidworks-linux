/*
 * bkcolorref.exe: reference probe for the black bar under the search box of SOLIDWORKS' Material dialog.
 * Run it on Windows and under Wine and compare the output (it also writes bkcolorref.txt next to the exe).
 *
 * SOLIDWORKS sets SetWindowTheme(tree, L"EXPLORER") on the material tree, reads TVM_GETBKCOLOR, and fills
 * the lower part of its search control with that colour (CDC::FillSolidRect = SetBkColor + ExtTextOut
 * ETO_OPAQUE). Under Wine TVM_GETBKCOLOR returns -1 (0xFFFFFFFF) and the fill comes out black. This probe
 * reports (1) what a comctl32 v6 tree view returns for TVM_GETBKCOLOR before and after the Explorer theme,
 * and (2) which colour SetBkColor(0xFFFFFFFF) + ExtTextOut(ETO_OPAQUE) and a 0xFFFFFFFF brush produce on a
 * window DC and on a 32-bpp DIB section.
 * Build: x86_64-w64-mingw32-gcc -O2 -o bkcolorref.exe bkcolorref.c -lcomctl32 -luxtheme -lgdi32 -luser32
 */
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <stdio.h>

static FILE *out;

static void say(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt); vprintf(fmt, args); va_end(args);
    if (out) { va_start(args, fmt); vfprintf(out, fmt, args); va_end(args); fflush(out); }
}

static ULONG_PTR activate_v6(void)
{
    static const char manifest[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" "
        "version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
        "</dependentAssembly></dependency></assembly>";
    char path[MAX_PATH];
    ACTCTXA ctx = {sizeof ctx};
    ULONG_PTR cookie = 0;
    DWORD written;
    HANDLE file, actctx;

    GetTempPathA(sizeof path, path);
    strcat(path, "bkcolorref.manifest");
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, manifest, sizeof manifest - 1, &written, NULL);
    CloseHandle(file);
    ctx.lpSource = path;
    actctx = CreateActCtxA(&ctx);
    if (actctx != INVALID_HANDLE_VALUE) ActivateActCtx(actctx, &cookie);
    return cookie;
}

static COLORREF fill_and_read(HDC dc, int how)
{
    RECT rc = {0, 0, 16, 16};
    HBRUSH brush;
    switch (how)
    {
    case 0: /* what CDC::FillSolidRect does */
        SetBkColor(dc, 0xffffffff);
        ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &rc, NULL, 0, NULL);
        break;
    case 1:
        brush = CreateSolidBrush(0xffffffff);
        FillRect(dc, &rc, brush);
        DeleteObject(brush);
        break;
    case 2: /* PALETTEINDEX out of range, for comparison */
        SetBkColor(dc, PALETTEINDEX(0xffff));
        ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &rc, NULL, 0, NULL);
        break;
    }
    GdiFlush();
    return GetPixel(dc, 8, 8);
}

int main(void)
{
    static const char *what[] = {"SetBkColor(0xFFFFFFFF) + ExtTextOut(ETO_OPAQUE)", "CreateSolidBrush(0xFFFFFFFF) + FillRect",
                                 "SetBkColor(PALETTEINDEX(0xFFFF)) + ExtTextOut(ETO_OPAQUE)"};
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_TREEVIEW_CLASSES};
    BITMAPINFO bmi = {{sizeof(BITMAPINFOHEADER), 16, -16, 1, 32, BI_RGB}};
    char path[MAX_PATH], *slash;
    HWND parent, tree;
    HDC dc, mem;
    HBITMAP dib;
    void *bits;
    int i;

    GetModuleFileNameA(NULL, path, sizeof path);
    if ((slash = strrchr(path, '\\'))) strcpy(slash + 1, "bkcolorref.txt");
    out = fopen(path, "w");

    activate_v6();
    InitCommonControlsEx(&icc);
    say("comctl32 v6 tree view (theme active: %d, app themed: %d)\n", IsThemeActive(), IsAppThemed());
    parent = CreateWindowA("static", "bkcolorref", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 300, 300, 0, 0, 0, 0);
    tree = CreateWindowA(WC_TREEVIEWA, "", WS_CHILD | WS_VISIBLE | WS_BORDER | TVS_HASLINES, 10, 10, 200, 200, parent, 0, 0, 0);
    say("  TVM_GETBKCOLOR default:                %08lx\n", (DWORD)SendMessageA(tree, TVM_GETBKCOLOR, 0, 0));
    SetWindowTheme(tree, L"EXPLORER", NULL);
    say("  TVM_GETBKCOLOR after Explorer theme:   %08lx\n", (DWORD)SendMessageA(tree, TVM_GETBKCOLOR, 0, 0));
    say("  TVM_GETTEXTCOLOR after Explorer theme: %08lx\n", (DWORD)SendMessageA(tree, TVM_GETTEXTCOLOR, 0, 0));
    say("  GetSysColor(COLOR_WINDOW):             %08lx\n", GetSysColor(COLOR_WINDOW));

    UpdateWindow(parent);
    dc = GetDC(parent);
    say("window DC (%d bpp):\n", GetDeviceCaps(dc, BITSPIXEL));
    for (i = 0; i < 3; i++) say("  %-58s -> %08lx\n", what[i], fill_and_read(dc, i));
    ReleaseDC(parent, dc);

    mem = CreateCompatibleDC(NULL);
    dib = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    SelectObject(mem, dib);
    say("32-bpp DIB section:\n");
    for (i = 0; i < 3; i++) say("  %-58s -> %08lx\n", what[i], fill_and_read(mem, i));
    DeleteDC(mem);
    DeleteObject(dib);
    DestroyWindow(parent);
    if (out) fclose(out);
    return 0;
}
