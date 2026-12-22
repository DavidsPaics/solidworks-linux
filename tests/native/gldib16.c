/*
 * gldib16.exe: OpenGL into a 16-bit (r5g5b5) DIB section.
 *
 * Windows' software renderer offers r5g5b5 DRAW_TO_BITMAP | SUPPORT_GDI formats with 16 color bits
 * (Wine's test_16bit_bitmap_rendering describes them). Wine had none and refused 16-bit requests
 * on memory DCs, so ChoosePixelFormat returned 0. SOLIDWORKS Simulation renders the frames of
 * Animate > Save as AVI file that way and ignores the failure: every frame was black.
 *
 * Chooses a format with SOLIDWORKS' flags (0x38), draws a 64x48 image with a different color in
 * each quarter, and reads the DIB directly. Also checks that 24 and 32-bit requests still work.
 * Exit 0 when all checks pass.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o gldib16.exe gldib16.c -lopengl32 -lgdi32
 */
#include <windows.h>
#include <GL/gl.h>
#include <stdio.h>

static int failures;
static void check(int ok, const char *what) { printf("%s: %s\n", ok ? "ok" : "FAIL", what); if (!ok) failures++; }

static DWORD pixel(const BYTE *bits, int bpp, int x, int y)
{
    int stride = (64 * bpp + 31) / 32 * 4;
    const BYTE *p = bits + y * stride + x * bpp / 8;
    if (bpp == 16) return *(const WORD *)p & 0x7fff;
    return p[0] | p[1] << 8 | p[2] << 16;
}

static void test(int bpp)
{
    static const float c[4][3] = {{1,0,0},{0,1,0},{0,0,1},{1,1,1}};
    static const DWORD e16[4] = {0x7c00, 0x03e0, 0x001f, 0x7fff}, e24[4] = {0xff0000, 0xff00, 0xff, 0xffffff};
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), 64, 48, 1, bpp, BI_RGB}};
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1, PFD_DRAW_TO_BITMAP | PFD_SUPPORT_GDI | PFD_SUPPORT_OPENGL, PFD_TYPE_RGBA, bpp};
    HDC dc = CreateCompatibleDC(NULL);
    void *bits;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0), old = SelectObject(dc, bmp);
    HGLRC gl = NULL;
    int fmt, i, good = 1;

    pfd.cDepthBits = 16;
    fmt = ChoosePixelFormat(dc, &pfd);
    printf("%d bit: format %d\n", bpp, fmt);
    check(fmt != 0, "ChoosePixelFormat");
    if (fmt)
    {
        DescribePixelFormat(dc, fmt, sizeof(pfd), &pfd);
        printf("   flags %#lx color %u rgb %u/%u/%u shifts %u/%u/%u alpha %u depth %u\n", pfd.dwFlags, pfd.cColorBits,
               pfd.cRedBits, pfd.cGreenBits, pfd.cBlueBits, pfd.cRedShift, pfd.cGreenShift, pfd.cBlueShift, pfd.cAlphaBits, pfd.cDepthBits);
        if (bpp == 16) check(pfd.cColorBits == 16 && pfd.cRedBits == 5 && pfd.cGreenBits == 5 && pfd.cBlueBits == 5 &&
                             pfd.cRedShift == 10 && pfd.cGreenShift == 5 && !pfd.cBlueShift, "r5g5b5 format");
        check(SetPixelFormat(dc, fmt, &pfd) && (gl = wglCreateContext(dc)) && wglMakeCurrent(dc, gl), "context on the memory DC");
    }
    if (gl)
    {
        glViewport(0, 0, 64, 48);
        glEnable(GL_SCISSOR_TEST);
        for (i = 0; i < 4; i++)
        {
            glScissor((i & 1) * 32, (i >> 1) * 24, 32, 24);
            glClearColor(c[i][0], c[i][1], c[i][2], 1);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        glFinish();
        GdiFlush();
        for (i = 0; i < 4; i++) /* a bottom-up DIB has GL's row order */
        {
            DWORD got = pixel(bits, bpp, (i & 1) * 32 + 9, (i >> 1) * 24 + 7), want = bpp == 16 ? e16[i] : e24[i];
            if (got != want) { good = 0; printf("   quarter %d: %#lx, expected %#lx\n", i, got, want); }
        }
        check(good, "the image is in the DIB");
        wglMakeCurrent(NULL, NULL);
        wglDeleteContext(gl);
    }
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
}

int main(void)
{
    test(16);
    test(24);
    test(32);
    printf("%s\n", failures ? "FAIL" : "all checks passed");
    return !!failures;
}
