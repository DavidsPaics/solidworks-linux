/*
 * glmemdc.exe: OpenGL rendering into a memory DC (PFD_DRAW_TO_BITMAP) at several DIB depths (patch 0036).
 *
 * SOLIDWORKS renders the drawing View Palette thumbnails with OpenGL into an 80x64 24 bpp DIB
 * section.  Wine renders memory DCs through a pbuffer and copied it to and from the DIB as
 * 32 bpp BGRA whatever the DIB depth, so 24 bpp thumbnails came out as coloured stripes.
 *
 * For each depth and row order this paints the DIB blue with GDI, makes a GL context current
 * on it (Wine uploads the DIB then), draws a red quad over the bottom-left quarter without
 * clearing, calls glFinish and checks every pixel through GDI: red in the quad, blue elsewhere.
 * Prints one "ok" line per case and exits 0 on success.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -o glmemdc.exe glmemdc.c -lopengl32 -lgdi32
 */
#include <windows.h>
#include <GL/gl.h>
#include <stdio.h>

static int failures;

static int close_to(COLORREF c, COLORREF want)
{
    /* 16 bpp keeps 5 or 6 bits per channel */
    return abs(GetRValue(c) - GetRValue(want)) <= 8 && abs(GetGValue(c) - GetGValue(want)) <= 8 &&
           abs(GetBValue(c) - GetBValue(want)) <= 8;
}

static void run_case(int bpp, BOOL bitfields565, BOOL top_down)
{
    struct { BITMAPINFOHEADER h; DWORD masks[3]; } bmi = {{sizeof(BITMAPINFOHEADER), 80, top_down ? -64 : 64, 1, bpp, BI_RGB}};
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1, PFD_DRAW_TO_BITMAP | PFD_SUPPORT_OPENGL | PFD_SUPPORT_GDI, PFD_TYPE_RGBA, 24};
    char name[64];
    void *bits;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp, old;
    HGLRC rc;
    HBRUSH blue = CreateSolidBrush(RGB(0, 0, 255));
    RECT all = {0, 0, 80, 64};
    int x, y, bad = 0, format;

    sprintf(name, "%d bpp%s %s", bpp, bitfields565 ? " 565" : "", top_down ? "top-down" : "bottom-up");
    if (bitfields565)
    {
        bmi.h.biCompression = BI_BITFIELDS;
        bmi.masks[0] = 0xf800; bmi.masks[1] = 0x07e0; bmi.masks[2] = 0x001f;
    }
    bmp = CreateDIBSection(dc, (BITMAPINFO *)&bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    old = SelectObject(dc, bmp);
    FillRect(dc, &all, blue);
    GdiFlush();

    pfd.cDepthBits = 16;
    format = ChoosePixelFormat(dc, &pfd);
    if (!format || !SetPixelFormat(dc, format, &pfd) || !(rc = wglCreateContext(dc)) || !wglMakeCurrent(dc, rc))
    {
        printf("FAIL %s: no GL context on the memory DC (format %d, error %lu)\n", name, format, GetLastError());
        failures++;
        goto out;
    }
    glViewport(0, 0, 80, 64);
    glDisable(GL_DEPTH_TEST);
    glColor3f(1.0f, 0.0f, 0.0f);
    glRectf(-1.0f, -1.0f, 0.0f, 0.0f); /* bottom-left quarter */
    glFinish();

    for (y = 0; y < 64; y++)
        for (x = 0; x < 80; x++)
        {
            COLORREF want = (x < 40 && y >= 32) ? RGB(255, 0, 0) : RGB(0, 0, 255), got = GetPixel(dc, x, y);
            if (!close_to(got, want) && bad++ < 3)
                printf("FAIL %s: pixel (%d,%d) is #%02x%02x%02x, expected #%02x%02x%02x\n", name, x, y,
                       GetRValue(got), GetGValue(got), GetBValue(got), GetRValue(want), GetGValue(want), GetBValue(want));
        }
    if (bad) failures++;
    else printf("ok %s\n", name);

    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(rc);
out:
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteObject(blue);
    DeleteDC(dc);
}

int main(void)
{
    static const int depths[] = {32, 24, 16};
    int i, top_down;

    for (top_down = 0; top_down < 2; top_down++)
    {
        for (i = 0; i < 3; i++) run_case(depths[i], FALSE, top_down);
        run_case(16, TRUE, top_down);
    }
    printf(failures ? "%d failures\n" : "all passed\n", failures);
    return failures != 0;
}
