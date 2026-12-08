#!/usr/bin/env python3
"""xi2watch.py SECONDS - print raw XInput2 button presses/releases the X server receives, with
the X window under the pointer at that moment (diagnostics: does a click reach XWayland at all,
and which X window would get it). Needs python-xlib (in the project venv)."""
import sys, time
from Xlib import display, X
from Xlib.ext import xinput

d = display.Display()
root = d.screen().root
d.xinput_query_version()
root.xinput_select_events([(xinput.AllMasterDevices, xinput.RawButtonPressMask | xinput.RawButtonReleaseMask)])
end = time.time() + float(sys.argv[1] if len(sys.argv) > 1 else 5)
while time.time() < end:
    while d.pending_events():
        ev = d.next_event()
        if ev.type != X.GenericEvent:
            continue
        name = {xinput.RawButtonPress: "press", xinput.RawButtonRelease: "release"}.get(ev.evtype, ev.evtype)
        q = root.query_pointer()
        child = q.child.id if q.child else 0
        print(f"{time.time():.3f} raw {name} button {ev.data.detail} at ({q.root_x},{q.root_y}) "
              f"top-level child 0x{child:x}", flush=True)
    time.sleep(0.005)
