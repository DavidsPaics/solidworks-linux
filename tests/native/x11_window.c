/* A plain X11 window: "another program" for the focus tests. Runs until it is stopped. */
#include <X11/Xlib.h>
#include <X11/Xutil.h>

int main(int argc, char **argv)
{
    XWMHints hints = { .flags = InputHint | StateHint, .input = True, .initial_state = NormalState };
    Display *display = XOpenDisplay(NULL);
    XEvent event;
    Window window;

    if (!display || argc != 2) return 1;
    window = XCreateSimpleWindow(display, DefaultRootWindow(display), 800, 50, 300, 200, 0, 0,
                                 WhitePixel(display, DefaultScreen(display)));
    XStoreName(display, window, argv[1]);
    XSetWMHints(display, window, &hints);
    XSelectInput(display, window, KeyPressMask | FocusChangeMask);
    XMapWindow(display, window);
    while (!XNextEvent(display, &event)) { }
    return 0;
}
