#!/usr/bin/env python3
"""Print raw XInput2 button events and sample the window under the pointer.

Usage: xi2watch.py [SECONDS]
Requires python-xlib.
"""
import struct
import sys
import time

from Xlib import display
from Xlib.ext import ge, xinput

d = display.Display()
root = d.screen().root
if not (d.has_extension(ge.extname) and d.has_extension(xinput.extname)):
    sys.exit("This display does not support XInput2 generic events")

opcode = d.query_extension(xinput.extname).major_opcode
# XI 2.1 lets this client receive raw events during another client's pointer grab.
version = xinput.XIQueryVersion(display=d.display, opcode=opcode, major_version=2, minor_version=1)
if (version.major_version, version.minor_version) < (2, 1):
    print("XInput 2.1 unavailable: pointer grabs can hide raw button events", file=sys.stderr)

root.xinput_select_events([(xinput.AllMasterDevices, xinput.RawButtonPressMask | xinput.RawButtonReleaseMask)])
names = {xinput.RawButtonPress: "press", xinput.RawButtonRelease: "release"}
end = time.monotonic() + float(sys.argv[1] if len(sys.argv) > 1 else 5)
while time.monotonic() < end:
    while d.pending_events():
        ev = d.next_event()
        if ev.type != ge.GenericEventCode or ev.extension != opcode or ev.evtype not in names:
            continue
        # python-xlib leaves the RawEvent payload undecoded: device ID, time, button detail.
        event_time, button = struct.unpack_from("=2xII", ev.data)
        q = root.query_pointer()
        child = q.child.id if q.child else 0
        print(f"{time.time():.3f} raw {names[ev.evtype]} button {button} at ({q.root_x},{q.root_y}) "
              f"top-level child 0x{child:x}, X time {event_time} ms", flush=True)
    time.sleep(0.005)
