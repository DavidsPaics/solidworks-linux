/* Exit code 0 if another X11 program can take the pointer, 1 if a program (such as Wine) has grabbed it.
 * cc -O2 -Wall -o x11-pointer-grabbed x11_pointer_grabbed.c -lX11 */
#include <X11/Xlib.h>

int main(void)
{
    Display *display = XOpenDisplay( NULL );
    int ret;

    if (!display) return 2;
    ret = XGrabPointer( display, DefaultRootWindow( display ), False, ButtonPressMask, GrabModeAsync, GrabModeAsync, None, None, CurrentTime );
    XCloseDisplay( display );
    return ret != GrabSuccess;
}
