#!/usr/bin/env python3
"""Virtual absolute pointer for scripted UI tests on Wayland compositors.

XTEST pointer events are ignored by Xwayland under KWin, so tests drive a real (virtual)
input device instead: a uinput absolute pointer, like a VM's USB tablet. It moves the
real cursor. Needs write access to /dev/uinput (run as root).

  sudo tests/vpointer.py serve FIFO      run the device, read commands from FIFO
  echo "click 1200 800" > FIFO           X11 (Xwayland) coordinates

Commands: move X Y | down [btn] | up [btn] | click X Y [btn] | dclick X Y | drag X1 Y1 X2 Y2 [btn]
          | wheel N (positive = away from user)   btn: left|right|middle

Layout: SWL_XSCALE (Xwayland pixels per logical pixel, default from env or 1.0) and
SWL_LOGICAL (logical desktop size "WxH") map X11 coordinates to the compositor's space.
"""
import os
import sys
import time

from evdev import UInput, AbsInfo, ecodes as e

RANGE = 65535
BTN = {"left": e.BTN_LEFT, "right": e.BTN_RIGHT, "middle": e.BTN_MIDDLE}


def main():
    if len(sys.argv) < 3 or sys.argv[1] != "serve":
        print(__doc__)
        return 2
    fifo = sys.argv[2]
    scale = float(os.environ.get("SWL_XSCALE", "1"))
    lw, lh = (int(v) for v in os.environ["SWL_LOGICAL"].split("x"))
    caps = {
        e.EV_KEY: [e.BTN_LEFT, e.BTN_RIGHT, e.BTN_MIDDLE],
        e.EV_ABS: [(e.ABS_X, AbsInfo(0, 0, RANGE, 0, 0, 0)), (e.ABS_Y, AbsInfo(0, 0, RANGE, 0, 0, 0))],
        e.EV_REL: [e.REL_WHEEL],
    }
    ui = UInput(caps, name="swl-test-pointer", bustype=e.BUS_USB, vendor=0x1, product=0x1)
    time.sleep(1.0)  # let the compositor pick the device up

    def move(x, y):
        lx, ly = float(x) / scale, float(y) / scale
        ui.write(e.EV_ABS, e.ABS_X, max(0, min(RANGE, round(lx / lw * RANGE))))
        ui.write(e.EV_ABS, e.ABS_Y, max(0, min(RANGE, round(ly / lh * RANGE))))
        ui.syn()
        time.sleep(0.03)

    def button(b, down):
        ui.write(e.EV_KEY, BTN[b], 1 if down else 0)
        ui.syn()
        time.sleep(0.05)

    if not os.path.exists(fifo):
        os.mkfifo(fifo, 0o666)
    os.chmod(fifo, 0o666)
    while True:
        with open(fifo) as f:
            for line in f:
                a = line.split()
                if not a:
                    continue
                try:
                    c = a[0]
                    if c == "move":
                        move(a[1], a[2])
                    elif c in ("down", "up"):
                        button(a[1] if len(a) > 1 else "left", c == "down")
                    elif c == "click":
                        b = a[3] if len(a) > 3 else "left"
                        move(a[1], a[2]); button(b, True); button(b, False)
                    elif c == "dclick":
                        move(a[1], a[2])
                        for _ in range(2):
                            button("left", True); button("left", False)
                    elif c == "drag":
                        b = a[5] if len(a) > 5 else "left"
                        x1, y1, x2, y2 = (float(v) for v in a[1:5])
                        move(x1, y1); button(b, True)
                        for i in range(1, 21):
                            move(x1 + (x2 - x1) * i / 20, y1 + (y2 - y1) * i / 20)
                        button(b, False)
                    elif c == "wheel":
                        n = int(a[1])
                        for _ in range(abs(n)):
                            ui.write(e.EV_REL, e.REL_WHEEL, 1 if n > 0 else -1); ui.syn(); time.sleep(0.05)
                    elif c == "quit":
                        ui.close()
                        return 0
                except Exception as ex:  # keep serving
                    print("error:", line.strip(), ex, file=sys.stderr, flush=True)


if __name__ == "__main__":
    sys.exit(main())
