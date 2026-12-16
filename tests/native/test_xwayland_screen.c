/* Run on an isolated XWayland display of at least 640x480 with the Wine X11 driver. */
#include <stdio.h>
#include <windows.h>

static LRESULT CALLBACK window_proc(HWND window, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_PAINT)
    {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        HBRUSH blue = CreateSolidBrush(RGB(0, 0, 255));
        FillRect(dc, &paint.rcPaint, blue);
        DeleteObject(blue);
        EndPaint(window, &paint);
        return 0;
    }
    return DefWindowProcW(window, msg, wparam, lparam);
}

static BOOL show_layer(HINSTANCE instance, HDC screen, int x, int y, DWORD argb)
{
    const int size = 40;
    HWND window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"ScreenReadFixture",
                                  L"Layered popup", WS_POPUP, x, y, size, size, NULL, NULL, instance, NULL);
    BITMAPINFO info = { .bmiHeader = {sizeof(BITMAPINFOHEADER), size, -size, 1, 32, BI_RGB} };
    DWORD *pixels = NULL;
    HDC layer = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateDIBSection(layer, &info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    HGDIOBJ prev = SelectObject(layer, bitmap);
    POINT placement = {x, y}, source = {0, 0};
    SIZE dimensions = {size, size};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    BOOL updated = FALSE;

    if (window && pixels && prev)
    {
        for (int i = 0; i < size * size; ++i) pixels[i] = argb;
        updated = UpdateLayeredWindow(window, screen, &placement, &dimensions, layer, &source, 0, &blend, ULW_ALPHA);
        if (updated) ShowWindow(window, SW_SHOWNOACTIVATE);
    }
    if (prev) SelectObject(layer, prev);
    DeleteObject(bitmap);
    DeleteDC(layer);
    return updated;
}

static BOOL show_shaped_popup(HINSTANCE instance)
{
    WNDCLASSW cls = {
        .lpfnWndProc = DefWindowProcW, .hInstance = instance,
        .lpszClassName = L"ScreenShapeFixture", .hbrBackground = GetStockObject(WHITE_BRUSH),
    };
    if (!RegisterClassW(&cls)) return FALSE;
    HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, cls.lpszClassName,
                                  L"Shaped popup", WS_POPUP, 240, 310, 40, 40, NULL, NULL, instance, NULL);
    if (!window) return FALSE;

    HRGN shape = CreateRectRgn(0, 0, 40, 15);
    HRGN stem = CreateRectRgn(0, 15, 15, 40);
    BOOL applied = shape && stem && CombineRgn(shape, shape, stem, RGN_OR) != ERROR &&
                   SetWindowRgn(window, shape, TRUE);
    if (stem) DeleteObject(stem);
    if (!applied)
    {
        if (shape) DeleteObject(shape);
        DestroyWindow(window);
        return FALSE;
    }

    ShowWindow(window, SW_SHOWNOACTIVATE);
    UpdateWindow(window);
    return TRUE;
}

static BOOL check_colors(HDC dc, int origin)
{
    const struct { int x, y; COLORREF expected; } samples[] = {
        {230, 230, RGB(0, 0, 255)},     /* backdrop */
        {250, 250, RGB(255, 0, 0)},     /* opaque red */
        {270, 270, RGB(127, 128, 0)},   /* translucent green over red */
        {290, 290, RGB(0, 128, 127)},   /* translucent green over blue */
        {250, 320, RGB(255, 255, 255)}, /* inside the shaped popup */
        {250, 340, RGB(255, 255, 255)}, /* inside its vertical stem */
        {260, 330, RGB(0, 0, 255)},     /* outside the shape, under the popup's rectangle */
        {340, 340, RGB(0, 0, 255)},     /* transparent black over blue */
    };
    BOOL ok = TRUE;

    for (unsigned int i = 0; i < ARRAYSIZE(samples); ++i)
    {
        COLORREF expected = samples[i].expected;
        COLORREF actual = GetPixel(dc, samples[i].x - origin, samples[i].y - origin);
        if (actual == expected) continue;
        fprintf(stderr, "Pixel at (%d,%d) was %#08lx, expected %#08lx\n",
                samples[i].x, samples[i].y, actual, expected);
        ok = FALSE;
    }
    return ok;
}

int main(void)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    WNDCLASSW cls = {.lpfnWndProc = window_proc, .hInstance = instance, .lpszClassName = L"ScreenReadFixture"};
    HDC screen = GetDC(NULL);
    if (!screen || !RegisterClassW(&cls)) return 2;

    HWND base = CreateWindowExW(WS_EX_TOOLWINDOW, cls.lpszClassName, L"Opaque backdrop",
                                WS_POPUP | WS_VISIBLE, 200, 200, 200, 200, NULL, NULL, instance, NULL);
    if (!base) return 2;
    UpdateWindow(base);
    if (!show_layer(instance, screen, 240, 240, 0xffff0000) ||
        !show_layer(instance, screen, 260, 260, 0x80008000) ||
        !show_layer(instance, screen, 330, 330, 0x00000000) ||
        !show_shaped_popup(instance))
    {
        fprintf(stderr, "Could not create fixture windows (%lu)\n", GetLastError());
        return 2;
    }
    for (int i = 0; i < 10; ++i)
    {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(25);
    }

    puts("Checking GetPixel on the screen DC");
    BOOL ok = check_colors(screen, 0);
    HDC capture = CreateCompatibleDC(screen);
    HBITMAP buffer = CreateCompatibleBitmap(screen, 130, 130);
    HGDIOBJ prev = SelectObject(capture, buffer);
    puts("Checking a BitBlt copy from the screen DC");
    if (!prev || !BitBlt(capture, 0, 0, 130, 130, screen, 225, 225, SRCCOPY))
    {
        fprintf(stderr, "Could not capture screen rectangle (%lu)\n", GetLastError());
        ok = FALSE;
    }
    else ok &= check_colors(capture, 225);

    if (prev) SelectObject(capture, prev);
    DeleteObject(buffer);
    DeleteDC(capture);
    ReleaseDC(NULL, screen);
    if (ok) puts("XWayland capture checks passed");
    return !ok;
}
