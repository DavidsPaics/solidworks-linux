/* Deliver a pointer click through the private compositor used by the popup test. */
#include <gio/gio.h>
#include <gio/gunixfdlist.h>
#include <libei.h>
#include <linux/input-event-codes.h>
#include <X11/Xlib.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static const char service[] = "org.kde.KWin";
static const char object[] = "/org/kde/KWin/EIS/RemoteDesktop";
static const char interface[] = "org.kde.KWin.EIS.RemoteDesktop";

static void sleep_ms(unsigned int milliseconds)
{
    struct timespec delay = {milliseconds / 1000, (milliseconds % 1000) * 1000000L};

    nanosleep(&delay, NULL);
}

static struct ei_device *get_pointer(struct ei *context)
{
    struct pollfd fd = {ei_get_fd(context), POLLIN, 0};
    uint64_t deadline = ei_now(context) + 3000000;
    struct ei_device *pointer = NULL;

    while (!pointer && ei_now(context) < deadline)
    {
        struct ei_event *event;

        ei_dispatch(context);
        while ((event = ei_get_event(context)))
        {
            enum ei_event_type type = ei_event_get_type(event);

            if (type == EI_EVENT_SEAT_ADDED)
                ei_seat_bind_capabilities(ei_event_get_seat(event), EI_DEVICE_CAP_POINTER_ABSOLUTE,
                                          EI_DEVICE_CAP_BUTTON, NULL);
            if (type == EI_EVENT_DEVICE_RESUMED && !pointer)
            {
                struct ei_device *device = ei_event_get_device(event);

                if (ei_device_has_capability(device, EI_DEVICE_CAP_POINTER_ABSOLUTE) &&
                    ei_device_has_capability(device, EI_DEVICE_CAP_BUTTON))
                    pointer = ei_device_ref(device);
            }
            ei_event_unref(event);
            if (type == EI_EVENT_DISCONNECT) return pointer;
        }
        if (!pointer && poll(&fd, 1, 200) < 0) break;
    }
    return pointer;
}

static bool pointer_reached(Window target, int x, int y)
{
    Display *display = XOpenDisplay(NULL);
    Window root, child = None;
    int root_x = 0, root_y = 0, window_x, window_y, i;
    unsigned int mask;

    if (!display) return false;
    for (i = 0; i < 30; i++)
    {
        if (XQueryPointer(display, DefaultRootWindow(display), &root, &child,
                          &root_x, &root_y, &window_x, &window_y, &mask) &&
            child == target && root_x == x && root_y == y)
            break;
        sleep_ms(25);
    }
    XCloseDisplay(display);
    if (i < 30) return true;
    fprintf(stderr, "Pointer at (%d,%d) targets X window %lu, expected (%d,%d) on %lu\n",
            root_x, root_y, child, x, y, target);
    return false;
}

int main(int argc, char **argv)
{
    const char *runtime = getenv("XDG_RUNTIME_DIR"), *fixture_runtime = getenv("SWL_POPUP_TEST_RUNTIME");
    g_autoptr(GError) error = NULL;
    g_autoptr(GUnixFDList) descriptors = NULL;
    g_autoptr(GDBusConnection) bus = NULL;
    g_autoptr(GVariant) result = NULL;
    struct ei *context;
    struct ei_device *pointer;
    unsigned int duration;
    int x, y, index, fd, cookie;
    Window target;
    bool reached;

    if (argc != 5 || !runtime || !fixture_runtime || strcmp(runtime, fixture_runtime) ||
        !getenv("WAYLAND_DISPLAY") || !getenv("DISPLAY"))
        return 2;
    x = atoi(argv[1]);
    y = atoi(argv[2]);
    duration = atoi(argv[3]);
    target = strtoul(argv[4], NULL, 10);

    bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &error);
    if (bus)
        result = g_dbus_connection_call_with_unix_fd_list_sync(bus, service, object, interface,
                    "connectToEIS", g_variant_new("(i)", 2), G_VARIANT_TYPE("(hi)"), G_DBUS_CALL_FLAGS_NONE,
                    4000, NULL, &descriptors, NULL, &error);
    if (result)
    {
        g_variant_get(result, "(hi)", &index, &cookie);
        fd = g_unix_fd_list_get(descriptors, index, &error);
    }
    else fd = -1;
    if (fd < 0)
    {
        fprintf(stderr, "Could not open the private KWin EIS connection: %s\n", error->message);
        return 1;
    }

    context = ei_new_sender(NULL);
    if (!context)
    {
        close(fd);
        fputs("Could not allocate the private EIS client.\n", stderr);
        return 1;
    }
    ei_configure_name(context, "SOLIDWORKS private popup test");
    if (ei_setup_backend_fd(context, fd) < 0 || !(pointer = get_pointer(context)))
    {
        fputs("The private KWin session did not provide an active absolute pointer.\n", stderr);
        ei_unref(context);
        return 1;
    }

    ei_device_start_emulating(pointer, 1);
    ei_device_pointer_motion_absolute(pointer, x, y);
    ei_device_frame(pointer, ei_now(context));
    reached = pointer_reached(target, x, y);
    if (reached)
    {
        /* Let the XWayland client process the pointer move before clicking. */
        sleep_ms(70);
        ei_device_button_button(pointer, BTN_LEFT, true);
        ei_device_frame(pointer, ei_now(context));
        sleep_ms(duration);
        ei_device_button_button(pointer, BTN_LEFT, false);
        ei_device_frame(pointer, ei_now(context));
        sleep_ms(60);
    }
    ei_device_stop_emulating(pointer);
    ei_device_unref(pointer);
    ei_unref(context);
    g_clear_pointer(&result, g_variant_unref);
    result = g_dbus_connection_call_sync(bus, service, object, interface, "disconnect",
                                         g_variant_new("(i)", cookie), NULL,
                                         G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL);
    return !reached;
}
