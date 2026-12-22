/*
 * glbusy.exe: two threads competing for one OpenGL context.
 *
 * On Windows wglMakeCurrent fails with ERROR_BUSY while the context is current in another thread,
 * and programs rely on that to hand a context between threads. Wine checked the owner thread and
 * recorded it after making the context current, without a lock: two threads could both pass the
 * check, and the second glXMakeContextCurrent then got a BadAccess X error, which ends the process.
 * SOLIDWORKS died that way during Save As while a Simulation animation was playing.
 *
 * Wine also cleared the owner when a thread made the context it already had current again, as
 * render loops do, so another thread could then take a context that was still current.
 *
 * First check: the main thread makes the context current twice, then another thread must get
 * ERROR_BUSY. Second check: both threads loop: wglMakeCurrent(hdc, ctx), count it if it worked or
 * check ERROR_BUSY if not, glClear, wglMakeCurrent(NULL, NULL). Prints the counts; exit 0 when the
 * first check passed, both threads got the context, every failure was ERROR_BUSY, and the process
 * survived.
 * Build: x86_64-w64-mingw32-gcc -O2 -o glbusy.exe glbusy.c -lopengl32 -lgdi32 -luser32
 */
#include <windows.h>
#include <GL/gl.h>
#include <stdio.h>

static HDC hdc;
static HGLRC ctx;
static volatile LONG stop;
static LONG got[2], busy[2], other[2];

static BOOL other_ret;
static DWORD other_error;

static DWORD WINAPI try_once(void *arg)
{
    SetLastError(0xdeadbeef);
    if ((other_ret = wglMakeCurrent(hdc, ctx))) wglMakeCurrent(NULL, NULL);
    other_error = GetLastError();
    return 0;
}

static DWORD WINAPI worker(void *arg)
{
    int i = (int)(INT_PTR)arg;
    while (!stop)
    {
        if (wglMakeCurrent(hdc, ctx))
        {
            InterlockedIncrement(&got[i]);
            glClear(GL_COLOR_BUFFER_BIT);
            wglMakeCurrent(NULL, NULL);
        }
        else if (GetLastError() == ERROR_BUSY) InterlockedIncrement(&busy[i]);
        else InterlockedIncrement(&other[i]);
    }
    return 0;
}

int main(void)
{
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    HWND hwnd = CreateWindowA("static", "glbusy", WS_POPUP | WS_VISIBLE, 0, 0, 64, 64, 0, 0, 0, 0);
    HANDLE threads[2];
    int format;

    hdc = GetDC(hwnd);
    format = ChoosePixelFormat(hdc, &pfd);
    if (!format || !SetPixelFormat(hdc, format, &pfd) || !(ctx = wglCreateContext(hdc)))
    {
        printf("skip: no OpenGL context (%lu)\n", GetLastError());
        return 0;
    }

    /* current twice in this thread: still owned by it */
    wglMakeCurrent(hdc, ctx);
    wglMakeCurrent(hdc, ctx);
    threads[0] = CreateThread(NULL, 0, try_once, NULL, 0, NULL);
    WaitForSingleObject(threads[0], INFINITE);
    wglMakeCurrent(NULL, NULL);
    printf("%s: other thread's wglMakeCurrent while current here (made current twice) -> %d, error %lu\n",
           !other_ret && other_error == ERROR_BUSY ? "ok" : "FAIL", other_ret, other_error);
    fflush(stdout);
    if (other_ret || other_error != ERROR_BUSY) return 1;

    for (int i = 0; i < 2; i++) threads[i] = CreateThread(NULL, 0, worker, (void *)(INT_PTR)i, 0, NULL);
    Sleep(3000);
    stop = 1;
    WaitForMultipleObjects(2, threads, TRUE, INFINITE);

    for (int i = 0; i < 2; i++)
        printf("thread %d: current %ld times, ERROR_BUSY %ld, other errors %ld\n", i, got[i], busy[i], other[i]);
    wglDeleteContext(ctx);
    ReleaseDC(hwnd, hdc);
    DestroyWindow(hwnd);
    if (got[0] && got[1] && !other[0] && !other[1]) { printf("ok: the process survived and both threads got the context\n"); return 0; }
    printf("FAIL\n");
    return 1;
}
