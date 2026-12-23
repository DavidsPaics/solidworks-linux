/*
 * xdnd_drop FILE-URI: drop a file on the window "SWL drop target" with the X11 drag and drop protocol, then close
 * the window "SWL drop dialog" like a window manager does. Used with test_drop_dialog.c.
 * Exit 0 = the target accepted the drop and reported the end of it.
 * Build: cc -O2 -Wall -Wextra -o xdnd_drop xdnd_drop.c -lX11
 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

static Display *display;
static Window source;
static const char *uri;

static Atom atom(const char *name) { return XInternAtom(display, name, False); }

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static Window find(Window parent, const char *title)
{
    Window root, up, *children = NULL, found = None;
    unsigned int count = 0, i;
    char *name = NULL;

    if (XFetchName(display, parent, &name) && name)
    {
        if (!strcmp(name, title)) found = parent;
        XFree(name);
    }
    if (found || !XQueryTree(display, parent, &root, &up, &children, &count)) return found;
    for (i = 0; i < count && !found; i++) found = find(children[i], title);
    if (children) XFree(children);
    return found;
}

static Window wait_window(const char *title, double seconds)
{
    double end = now() + seconds;
    Window window;

    while (!(window = find(DefaultRootWindow(display), title)) && now() < end)
        nanosleep(&(struct timespec){ 0, 50000000 }, NULL);
    return window;
}

static void send(Window to, const char *type, long l0, long l1, long l2, long l3, long l4)
{
    XEvent e = { 0 };

    e.xclient.type = ClientMessage;
    e.xclient.window = to;
    e.xclient.message_type = atom(type);
    e.xclient.format = 32;
    e.xclient.data.l[0] = l0; e.xclient.data.l[1] = l1; e.xclient.data.l[2] = l2;
    e.xclient.data.l[3] = l3; e.xclient.data.l[4] = l4;
    XSendEvent(display, to, False, NoEventMask, &e);
    XFlush(display);
}

/* hand out the file name when asked; return 1 once the wanted message arrives */
static int wait_message(const char *type, XClientMessageEvent *message, double seconds)
{
    double end = now() + seconds;
    XEvent e;

    while (now() < end)
    {
        if (!XPending(display)) { nanosleep(&(struct timespec){ 0, 10000000 }, NULL); continue; }
        XNextEvent(display, &e);
        if (e.type == SelectionRequest)
        {
            XSelectionRequestEvent *request = &e.xselectionrequest;
            XEvent reply = { 0 };

            reply.xselection.type = SelectionNotify;
            reply.xselection.requestor = request->requestor;
            reply.xselection.selection = request->selection;
            reply.xselection.target = request->target;
            reply.xselection.time = request->time;
            if (request->target == atom("text/uri-list"))
            {
                reply.xselection.property = request->property;
                XChangeProperty(display, request->requestor, request->property, request->target, 8, PropModeReplace,
                                (const unsigned char *)uri, strlen(uri));
            }
            XSendEvent(display, request->requestor, False, NoEventMask, &reply);
        }
        else if (e.type == ClientMessage && e.xclient.message_type == atom(type))
        {
            *message = e.xclient;
            return 1;
        }
    }
    fprintf(stderr, "no %s\n", type);
    return 0;
}

int main(int argc, char **argv)
{
    XClientMessageEvent message;
    Window target, dialog, child;
    int x, y;

    if (argc != 2 || !(display = XOpenDisplay(NULL))) return 2;
    uri = argv[1];
    source = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, 1, 1, 0, 0, 0);
    if (!(target = wait_window("SWL drop target", 20))) { fprintf(stderr, "no drop target\n"); return 1; }
    nanosleep(&(struct timespec){ 0, 500000000 }, NULL);
    XTranslateCoordinates(display, target, DefaultRootWindow(display), 100, 100, &x, &y, &child);
    XSetSelectionOwner(display, atom("XdndSelection"), source, CurrentTime);

    send(target, "XdndEnter", source, 5L << 24, atom("text/uri-list"), None, None);
    /* the first position enters the target, the second one asks it */
    send(target, "XdndPosition", source, 0, (long)x << 16 | y, CurrentTime, atom("XdndActionCopy"));
    if (!wait_message("XdndStatus", &message, 5)) return 1;
    send(target, "XdndPosition", source, 0, (long)(x + 1) << 16 | y, CurrentTime, atom("XdndActionCopy"));
    if (!wait_message("XdndStatus", &message, 5)) return 1;
    if (!(message.data.l[1] & 1)) { fprintf(stderr, "drop not accepted\n"); return 1; }
    send(target, "XdndDrop", source, 0, CurrentTime, 0, 0);

    if (!(dialog = wait_window("SWL drop dialog", 5))) { fprintf(stderr, "no dialog\n"); return 1; }
    nanosleep(&(struct timespec){ 0, 300000000 }, NULL);
    send(dialog, "WM_PROTOCOLS", atom("WM_DELETE_WINDOW"), CurrentTime, 0, 0, 0);
    if (!wait_message("XdndFinished", &message, 8)) return 1;
    if (!(message.data.l[1] & 1)) { fprintf(stderr, "the drop failed\n"); return 1; }
    return 0;
}
