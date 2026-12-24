/*
 * x11_compositor COMMAND...: runs a command while the X server gives every window its own contents, as with the
 * compositing manager of a desktop. The windows still appear on the screen. Exits with the result of the command.
 *
 * Build: cc -O2 -o x11-compositor x11_compositor.c -lX11 -lXcomposite
 */
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/extensions/Xcomposite.h>

int main( int argc, char **argv )
{
    Display *display = XOpenDisplay( NULL );
    int event, error, status;
    Window owner;
    Atom atom;
    pid_t pid;

    if (argc < 2 || !display || !XCompositeQueryExtension( display, &event, &error ))
    {
        fprintf( stderr, "x11_compositor: no command, no display or no Composite extension\n" );
        return 2;
    }
    atom = XInternAtom( display, "_NET_WM_CM_S0", False );
    if (XGetSelectionOwner( display, atom ) == None)    /* otherwise the desktop does it already */
    {
        owner = XCreateSimpleWindow( display, DefaultRootWindow( display ), -1, -1, 1, 1, 0, 0, 0 );
        XSetSelectionOwner( display, atom, owner, CurrentTime );
        XCompositeRedirectSubwindows( display, DefaultRootWindow( display ), CompositeRedirectAutomatic );
    }
    XSync( display, False );

    if (!(pid = fork()))
    {
        execvp( argv[1], argv + 1 );
        _exit( 127 );
    }
    if (pid < 0 || waitpid( pid, &status, 0 ) != pid || !WIFEXITED( status )) return 1;
    return WEXITSTATUS( status );
}
