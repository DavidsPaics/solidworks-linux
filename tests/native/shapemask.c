/*
 * shapemask.exe: a window with a region must cover exactly the pixels of that region.
 *
 * Wine turned a strip that lies within one byte of the 1 bpp mask into the pixels to the right of it. The tip of
 * SOLIDWORKS' tooltips had a black line beside it for that reason.
 * The window has one row for every strip with a left edge of 0-15 and a width of 1-20 pixels.
 * Exit 0 = passed, 2 = the screen can't be read here.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o shapemask.exe shapemask.c -lgdi32 -luser32
 */
#include <stdio.h>
#include <windows.h>

#define LEFTS 16
#define WIDTHS 20
#define W 48
#define H (LEFTS * WIDTHS)

static HWND create(HBRUSH brush, const char *name, HWND owner)
{
    WNDCLASSA class = { 0, DefWindowProcA, 0, 0, NULL, NULL, NULL, brush, NULL, name };
    RegisterClassA(&class);
    return CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, name, name, WS_POPUP, 200, 200, W, H, owner, 0, 0, NULL);
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;
    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(10);
    }
}

int main(void)
{
    BITMAPINFO info = { { sizeof(info.bmiHeader), W, -H, 1, 32 } };
    HWND back = create(GetStockObject(WHITE_BRUSH), "shapemask back", 0), shaped = create(GetStockObject(BLACK_BRUSH), "shapemask", back);
    HRGN region = CreateRectRgn(0, 0, 0, 0), strip;
    HDC screen, dc = CreateCompatibleDC(0);
    DWORD *px;
    int x, y, bad = 0, black = 0;

    for (y = 0; y < H; y++)
    {
        int left = y / WIDTHS, width = y % WIDTHS + 1;
        strip = CreateRectRgn(left, y, left + width, y + 1);
        CombineRgn(region, region, strip, RGN_OR);
        DeleteObject(strip);
    }
    SelectObject(dc, CreateDIBSection(dc, &info, 0, (void **)&px, NULL, 0));
    SetWindowRgn(shaped, region, FALSE);
    ShowWindow(back, SW_SHOWNOACTIVATE); UpdateWindow(back); pump(300);
    ShowWindow(shaped, SW_SHOWNOACTIVATE); UpdateWindow(shaped); pump(700);
    screen = GetDC(0);
    BitBlt(dc, 0, 0, W, H, screen, 200, 200, SRCCOPY);
    GdiFlush();
    for (y = 0; y < H; y++) for (x = 0; x < W; x++)
    {
        int left = y / WIDTHS, width = y % WIDTHS + 1, inside = x >= left && x < left + width;
        DWORD color = px[y * W + x] & 0xffffff;
        if (color != 0 && color != 0xffffff) { printf("the screen can't be read\n"); return 2; }
        if (!color) black++;
        if (inside != !color && bad++ < 5)
            printf("strip %d-%d: pixel %d is %s\n", left, left + width, x, color ? "missing" : "drawn");
    }
    if (!black) { printf("the screen can't be read\n"); return 2; }
    printf(bad ? "FAILED: %d wrong pixels\n" : "ok\n", bad);
    return bad ? 1 : 0;
}
