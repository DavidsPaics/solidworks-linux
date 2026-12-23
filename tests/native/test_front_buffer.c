/* Draws like the simulator of SOLIDWORKS CAM: fill the back buffer, copy it to the front buffer, select the
 * back buffer again, and only then call glFlush. The picture has to appear without SwapBuffers.
 *
 * Checks a top-level window and a child window, which Wine draws off screen. SOLIDWORKS uses a child window.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_front_buffer.exe test_front_buffer.c -lopengl32 -lgdi32 -luser32
 */
#include <windows.h>
#include <GL/gl.h>
#include <stdio.h>

static int failures;

static void pump(int ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;
    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(5);
    }
}

static void check(HWND hwnd, const char *what, COLORREF expected)
{
    COLORREF color;
    HDC screen;
    POINT pt = {40, 40};
    pump(300);
    ClientToScreen(hwnd, &pt);
    screen = GetDC(0);
    color = GetPixel(screen, pt.x, pt.y);
    ReleaseDC(0, screen);
    if (color != expected) failures++;
    printf("%s %s: %06lx, expected %06lx\n", color == expected ? "ok    " : "FAILED", what, color, expected);
}

static void copy_to_front(float r, float g, float b, int width, int height)
{
    glDrawBuffer(GL_BACK);
    glClearColor(r, g, b, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glReadBuffer(GL_BACK);
    glDrawBuffer(GL_FRONT);
    glRasterPos2f(-1, -1);
    glCopyPixels(0, 0, width, height, GL_COLOR);
}

int main(void)
{
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
                                 PFD_TYPE_RGBA, 24};
    WNDCLASSA wc = {CS_OWNDC, DefWindowProcA, 0, 0, GetModuleHandleA(0), 0, 0, 0, 0, "front_buffer"};
    HWND parent, hwnd;
    HGLRC context;
    RECT rect;
    HDC hdc;
    int child;

    RegisterClassA(&wc);
    for (child = 0; child < 2; child++)
    {
        const char *kind = child ? "child window" : "top-level window";
        char text[100];

        parent = CreateWindowExA(WS_EX_TOPMOST, "front_buffer", "front buffer test", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
                                 200, 200, 300, 200, 0, 0, 0, 0);
        hwnd = child ? CreateWindowA("front_buffer", 0, WS_CHILD | WS_VISIBLE, 0, 0, 300, 200, parent, 0, 0, 0) : parent;
        pump(500);
        hdc = GetDC(hwnd);
        SetPixelFormat(hdc, ChoosePixelFormat(hdc, &pfd), &pfd);
        context = wglCreateContext(hdc);
        if (!context || !wglMakeCurrent(hdc, context))
        {
            printf("FAILED no OpenGL context, error %lu\n", GetLastError());
            return 1;
        }
        GetClientRect(hwnd, &rect);
        glViewport(0, 0, rect.right, rect.bottom);

        glClearColor(0, 0, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        SwapBuffers(hdc);
        sprintf(text, "%s, SwapBuffers", kind);
        check(hwnd, text, RGB(0, 0, 255));

        copy_to_front(1, 0, 0, rect.right, rect.bottom);
        glFlush();
        sprintf(text, "%s, flush while the front buffer is selected", kind);
        check(hwnd, text, RGB(255, 0, 0));

        copy_to_front(0, 1, 0, rect.right, rect.bottom);
        glDrawBuffer(GL_BACK);
        glFlush();
        sprintf(text, "%s, flush after selecting the back buffer again", kind);
        check(hwnd, text, RGB(0, 255, 0));

        glClearColor(1, 1, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glFlush();
        sprintf(text, "%s, the back buffer alone changes nothing", kind);
        check(hwnd, text, RGB(0, 255, 0));

        wglMakeCurrent(0, 0);
        wglDeleteContext(context);
        ReleaseDC(hwnd, hdc);
        DestroyWindow(parent);
    }
    printf("%d failures\n", failures);
    return failures;
}
