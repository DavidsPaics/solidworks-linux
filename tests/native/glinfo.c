/* Build: x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o glinfo.exe glinfo.c -lopengl32 -lgdi32 -luser32 */
#include <windows.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/wglext.h>
#include <stdio.h>
#include <string.h>

enum { DRAWABLE_SIZE = 64 };

static void win_error(const char *step)
{
    fprintf(stderr, "%s failed (Win32 error %lu)\n", step, GetLastError());
}

static PROC gl_proc(const char *name)
{
    PROC proc = wglGetProcAddress(name);
    ULONG_PTR address = (ULONG_PTR)proc;

    if (address <= 3 || address == (ULONG_PTR)-1)
    {
        fprintf(stderr, "%s is unavailable\n", name);
        return NULL;
    }
    return proc;
}

static int check_pixel(const char *stage, int x, int y, const GLubyte expected[3])
{
    GLubyte pixel[4] = {0};
    GLenum error;

    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    error = glGetError();
    if (error == GL_NO_ERROR && !memcmp(pixel, expected, 3)) return 1;
    fprintf(stderr, "%s at (%d,%d) expected %u,%u,%u, got %u,%u,%u (GL error 0x%x)\n",
            stage, x, y, expected[0], expected[1], expected[2], pixel[0], pixel[1], pixel[2], error);
    return 0;
}

static int legacy_render(HDC dc)
{
    const GLubyte green[] = {0, 255, 0}, blue[] = {0, 0, 255};

    glViewport(0, 0, DRAWABLE_SIZE, DRAWABLE_SIZE);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glColor3f(0, 1, 0);
    glBegin(GL_TRIANGLES);
    glVertex2f(-0.75f, -0.75f);
    glVertex2f(0.75f, -0.75f);
    glVertex2f(0, 0.75f);
    glEnd();
    if (!check_pixel("legacy triangle", DRAWABLE_SIZE / 2, DRAWABLE_SIZE / 2, green) ||
        !check_pixel("legacy background", 1, 1, blue)) return 0;
    if (!SwapBuffers(dc))
    {
        win_error("legacy SwapBuffers");
        return 0;
    }
    puts("Legacy draw, readback and swap passed");
    return 1;
}

static int core_render(HDC dc, HGLRC *context)
{
    const int attributes[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 4, WGL_CONTEXT_MINOR_VERSION_ARB, 0,
                              WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
    const GLubyte red[] = {255, 0, 0}, green[] = {0, 255, 0};
    PFNWGLCREATECONTEXTATTRIBSARBPROC create_context =
        (PFNWGLCREATECONTEXTATTRIBSARBPROC)(void (*)(void))gl_proc("wglCreateContextAttribsARB");
    PFNGLGENFRAMEBUFFERSPROC gen_framebuffers;
    PFNGLBINDFRAMEBUFFERPROC bind_framebuffer;
    PFNGLFRAMEBUFFERTEXTURE2DPROC attach_texture;
    PFNGLCHECKFRAMEBUFFERSTATUSPROC framebuffer_status;
    PFNGLBLITFRAMEBUFFERPROC blit_framebuffer;
    GLint major = 0, minor = 0, profile = 0;
    GLuint texture, fbo;
    GLenum status;

    if (!create_context) return 0;
    *context = create_context(dc, NULL, attributes);
    if (!*context || !wglMakeCurrent(dc, *context))
    {
        win_error("OpenGL 4 core context creation");
        return 0;
    }
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
    if (glGetError() != GL_NO_ERROR || major < 4 || !(profile & GL_CONTEXT_CORE_PROFILE_BIT))
    {
        fprintf(stderr, "Expected OpenGL 4 core, got %d.%d with profile mask 0x%x\n", major, minor, profile);
        return 0;
    }
    printf("Core context %d.%d\n", major, minor);

    gen_framebuffers = (PFNGLGENFRAMEBUFFERSPROC)(void (*)(void))gl_proc("glGenFramebuffers");
    bind_framebuffer = (PFNGLBINDFRAMEBUFFERPROC)(void (*)(void))gl_proc("glBindFramebuffer");
    attach_texture = (PFNGLFRAMEBUFFERTEXTURE2DPROC)(void (*)(void))gl_proc("glFramebufferTexture2D");
    framebuffer_status = (PFNGLCHECKFRAMEBUFFERSTATUSPROC)(void (*)(void))gl_proc("glCheckFramebufferStatus");
    blit_framebuffer = (PFNGLBLITFRAMEBUFFERPROC)(void (*)(void))gl_proc("glBlitFramebuffer");
    if (!gen_framebuffers || !bind_framebuffer || !attach_texture || !framebuffer_status || !blit_framebuffer)
        return 0;

    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, DRAWABLE_SIZE, DRAWABLE_SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    gen_framebuffers(1, &fbo);
    bind_framebuffer(GL_FRAMEBUFFER, fbo);
    attach_texture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    status = framebuffer_status(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        fprintf(stderr, "Core framebuffer incomplete (status 0x%x)\n", status);
        return 0;
    }
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, DRAWABLE_SIZE / 2, DRAWABLE_SIZE);
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    if (!check_pixel("core framebuffer attachment", 1, 1, green)) return 0;

    bind_framebuffer(GL_DRAW_FRAMEBUFFER, 0);
    blit_framebuffer(0, 0, DRAWABLE_SIZE, DRAWABLE_SIZE, 0, 0, DRAWABLE_SIZE, DRAWABLE_SIZE, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    bind_framebuffer(GL_READ_FRAMEBUFFER, 0);
    if (!check_pixel("core drawable left", 1, 1, green) ||
        !check_pixel("core drawable right", DRAWABLE_SIZE - 2, 1, red)) return 0;
    if (!SwapBuffers(dc))
    {
        win_error("core SwapBuffers");
        return 0;
    }
    puts("Core framebuffer, blit, readback and swap passed");
    return 1;
}

int main(int argc, char **argv)
{
    const PIXELFORMATDESCRIPTOR pfd = {
        .nSize = sizeof(pfd), .nVersion = 1,
        .dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
        .iPixelType = PFD_TYPE_RGBA, .cColorBits = 24, .cDepthBits = 24, .cStencilBits = 8,
    };
    WNDCLASSA window_class = {
        .style = CS_OWNDC, .lpfnWndProc = DefWindowProcA, .lpszClassName = "SWL GL probe",
    };
    int render = argc == 2 && !strcmp(argv[1], "--render");
    const char *vendor, *renderer, *version;
    HGLRC legacy = NULL, core = NULL;
    HWND hwnd = NULL;
    HDC dc = NULL;
    int format, result = 1;

    if (argc != 1 && !render)
    {
        fprintf(stderr, "Usage: glinfo.exe [--render]\n");
        return 2;
    }
    window_class.hInstance = GetModuleHandleA(NULL);
    if (!RegisterClassA(&window_class) ||
        !(hwnd = CreateWindowA(window_class.lpszClassName, "SWL GL probe", WS_POPUP,
                               0, 0, DRAWABLE_SIZE, DRAWABLE_SIZE, NULL, NULL, window_class.hInstance, NULL)) ||
        !(dc = GetDC(hwnd)))
    {
        win_error("OpenGL window or device context");
        goto done;
    }
    format = ChoosePixelFormat(dc, &pfd);
    if (!format || !SetPixelFormat(dc, format, &pfd))
    {
        win_error("OpenGL pixel format");
        goto done;
    }
    legacy = wglCreateContext(dc);
    if (!legacy || !wglMakeCurrent(dc, legacy))
    {
        win_error("Legacy OpenGL context creation");
        goto done;
    }
    vendor = (const char *)glGetString(GL_VENDOR);
    renderer = (const char *)glGetString(GL_RENDERER);
    version = (const char *)glGetString(GL_VERSION);
    if (!vendor || !renderer || !version)
    {
        fprintf(stderr, "OpenGL context did not report its identity\n");
        goto done;
    }
    printf("GL_VENDOR   %s\nGL_RENDERER %s\nGL_VERSION  %s\n", vendor, renderer, version);
    if (render)
    {
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        if (!legacy_render(dc) || !core_render(dc, &core)) goto done;
    }
    result = 0;

done:
    wglMakeCurrent(NULL, NULL);
    if (core) wglDeleteContext(core);
    if (legacy) wglDeleteContext(legacy);
    if (dc) ReleaseDC(hwnd, dc);
    if (hwnd) DestroyWindow(hwnd);
    return result;
}
