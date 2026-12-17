#!/usr/bin/env python3
"""Print raw XInput2 button events and sample the window under the pointer.

Usage: xi2watch.py [SECONDS]
Requires python-xlib.
"""
import select
import struct
import sys
import time

from Xlib import display, error
from Xlib.ext import ge, xinput


def sample_pointer(root):
    """Return root coordinates, the child chain, and whether the sample completed."""
    location = root.query_pointer()
    coordinates = (location.root_x, location.root_y)
    if not location.same_screen:
        return coordinates, [], False

    path = []
    child = location.child
    while child:
        if child.id in path:
            return coordinates, path, False
        path.append(child.id)
        try:
            query = child.query_pointer()
        except error.BadWindow:
            return coordinates, path, False
        if not query.same_screen or (query.root_x, query.root_y) != coordinates:
            return coordinates, path, False
        child = query.child
    return coordinates, path, True


def watch(connection, duration):
    if not (connection.has_extension(ge.extname) and connection.has_extension(xinput.extname)):
        sys.exit("This display does not support XInput2 generic events")

    opcode = connection.query_extension(xinput.extname).major_opcode
    # XI 2.1 lets this client receive raw events during another client's pointer grab.
    version = xinput.XIQueryVersion(display=connection.display, opcode=opcode, major_version=2, minor_version=1)
    has_source = (version.major_version, version.minor_version) >= (2, 1)
    if not has_source:
        print("XInput 2.1 unavailable: pointer grabs can hide raw button events", file=sys.stderr)

    root = connection.screen().root
    root.xinput_select_events([(xinput.AllMasterDevices, xinput.RawButtonPressMask | xinput.RawButtonReleaseMask)])
    connection.sync()
    names = {xinput.RawButtonPress: "press", xinput.RawButtonRelease: "release"}
    end = time.monotonic() + duration
    while (remaining := end - time.monotonic()) > 0:
        if not connection.pending_events():
            select.select([connection], [], [], remaining)
            continue

        event = connection.next_event()
        if event.type != ge.GenericEventCode or event.extension != opcode or event.evtype not in names:
            continue
        # python-xlib leaves the RawEvent payload undecoded after its generic header.
        device, event_time, button, source = struct.unpack_from("=HIIH", event.data)
        observed_at = time.time()
        (x, y), path, complete = sample_pointer(root)
        child = path[0] if path else 0
        path_text = "/".join(f"0x{window:x}" for window in path) or "(root)"
        print(f"{observed_at:.3f} raw {names[event.evtype]} button {button} at ({x},{y}) "
              f"top-level child 0x{child:x}, X time {event_time} ms, "
              f"device {device}, source {source if has_source else 'unknown'}, "
              f"sampled window path {path_text}{'' if complete else ' (incomplete)'}", flush=True)


if __name__ == "__main__":
    display_connection = display.Display()
    try:
        watch(display_connection, float(sys.argv[1] if len(sys.argv) > 1 else 5))
    finally:
        display_connection.close()
