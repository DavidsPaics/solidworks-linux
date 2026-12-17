/* Reproduce a window manager publishing an X11 active-window update. */
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    Display *display;
    Window window;
    Atom active_window;
    char *end;

    if (argc != 2) return 1;
    window = strtoul(argv[1], &end, 0);
    if (!window || *end) return 1;
    if (!(display = XOpenDisplay(NULL))) return 1;
    active_window = XInternAtom(display, "_NET_ACTIVE_WINDOW", False);
    XChangeProperty(display, DefaultRootWindow(display), active_window, XA_WINDOW, 32,
                    PropModeReplace, (const unsigned char *)&window, 1);
    XCloseDisplay(display);
    return 0;
}
