/* glinfo.exe - print the OpenGL vendor/renderer/version strings a Windows application sees.
 * Build: x86_64-w64-mingw32-gcc -O2 -o glinfo.exe glinfo.c -lopengl32 -lgdi32 -luser32 */
#include <windows.h>
#include <GL/gl.h>
#include <stdio.h>

int main(void)
{
    PIXELFORMATDESCRIPTOR pfd = { sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
                                  PFD_TYPE_RGBA, 32, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 24, 8 };
    HWND hwnd = CreateWindowA("STATIC", "glinfo", WS_POPUP, 0, 0, 16, 16, NULL, NULL, NULL, NULL);
    HDC dc = GetDC(hwnd);
    HGLRC rc;
    SetPixelFormat(dc, ChoosePixelFormat(dc, &pfd), &pfd);
    rc = wglCreateContext(dc);
    wglMakeCurrent(dc, rc);
    printf("GL_VENDOR   %s\nGL_RENDERER %s\nGL_VERSION  %s\n",
           (const char *)glGetString(GL_VENDOR), (const char *)glGetString(GL_RENDERER),
           (const char *)glGetString(GL_VERSION));
    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(rc);
    return 0;
}
