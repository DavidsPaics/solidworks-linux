/*
 * glformat.exe: wglChoosePixelFormatARB finds a format when only legacy extras are missing.
 *
 * SOLIDWORKS' Performance Pipeline 2020 asks for a window format with an accumulation buffer and copying
 * swaps. Mesa offers neither, so Wine returned no format, and SOLIDWORKS drew without a context.
 * Exit 0 = passed.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o glformat.exe glformat.c -lopengl32 -lgdi32 -luser32
 */
#include <windows.h>
#include <GL/gl.h>
#include <stdio.h>

typedef BOOL (WINAPI *choose_fn)(HDC, const int *, const FLOAT *, UINT, int *, UINT *);

static int failures;
static void check(int ok, const char *what) { printf("%s: %s\n", ok ? "ok" : "FAIL", what); if (!ok) failures++; }

static HWND window(void)
{
    return CreateWindowA("static", "glformat", WS_POPUP, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
}

int main(void)
{
    /* exactly what SOLIDWORKS 2026 passes */
    static const int solidworks[] = {
        0x2001, 1, 0x2010, 1, 0x2011, 1, 0x2013, 0x202b, 0x2003, 0x2027, 0x2014, 32, 0x2022, 24, 0x2023, 8,
        0x2015, 8, 0x2017, 8, 0x2019, 8, 0x201b, 8, 0x201d, 32, 0x201e, 8, 0x201f, 8, 0x2020, 8, 0x2012, 0,
        0x2007, 0x2029, 0};
    static const int impossible[] = {0x2001, 1, 0x2010, 1, 0x2022, 200, 0};
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    HWND first = window(), second = window();
    HDC dc = GetDC(first), dc2 = GetDC(second);
    int format = 0;
    UINT count = 0;
    choose_fn choose;
    HGLRC rc;
    BOOL ret;

    SetPixelFormat(dc, ChoosePixelFormat(dc, &pfd), &pfd);
    rc = wglCreateContext(dc);
    wglMakeCurrent(dc, rc);
    choose = (choose_fn)(void *)wglGetProcAddress("wglChoosePixelFormatARB");
    if (!choose) { printf("skipped: no wglChoosePixelFormatARB\n"); return 0; }

    ret = choose(dc2, solidworks, NULL, 1, &format, &count);
    check(ret && count == 1 && format > 0, "a format is found for SOLIDWORKS' request");
    if (count)
    {
        DescribePixelFormat(dc2, format, sizeof(pfd), &pfd);
        printf("    format %d: color %d depth %d stencil %d accum %d flags %#lx\n", format, pfd.cColorBits,
               pfd.cDepthBits, pfd.cStencilBits, pfd.cAccumBits, pfd.dwFlags);
        check(pfd.cDepthBits >= 24 && pfd.cStencilBits >= 8 && pfd.cAlphaBits >= 8 && (pfd.dwFlags & PFD_DOUBLEBUFFER),
              "it meets the other requirements");
        wglMakeCurrent(NULL, NULL);
        SetPixelFormat(dc2, format, &pfd);
        wglDeleteContext(rc);
        rc = wglCreateContext(dc2);
        check(rc && wglMakeCurrent(dc2, rc) && glGetString(GL_VERSION), "a context works with it");
    }
    count = 1;
    ret = choose(dc2, impossible, NULL, 1, &format, &count);
    check(ret && !count, "an impossible depth buffer still finds nothing");

    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(rc);
    printf("%s\n", failures ? "FAIL" : "all checks passed");
    return !!failures;
}
