#!/usr/bin/env python3
"""Virtual absolute pointer for scripted UI tests on Wayland compositors.

XTEST pointer events are ignored by Xwayland under KWin, so tests drive a real (virtual)
input device instead: a uinput absolute pointer, like a VM's USB tablet. It moves the
real cursor and needs write access to /dev/uinput.

  tests/vpointer.py serve FIFO           run the device, read commands from a private FIFO
  echo "click 1200 800" > FIFO           X11 (Xwayland) coordinates

Commands: move X Y | glide X Y | down [btn] | up [btn] | click X Y [btn] | dclick X Y | drag X1 Y1 X2 Y2 [btn]
          | wheel N (positive = away from user) | mark ID | quit   btn: left|right|middle
          | key NAME[+NAME...]  e.g. key enter, key ctrl+a, key shift+tab, key esc
          | type TEXT           letters, digits, space and US-layout symbols (\\ : _ ( ) ...)
glide moves in small steps from the last position, the way a real mouse moves; move jumps.
Use glide after picking an edge with Smart Dimension: SOLIDWORKS doesn't attach the dimension
to a cursor whose first move after the pick is one long jump.
Commands are queued: a script that sleeps after "glide" may be ahead of the pointer. Send
"mark ID" and wait for the line "mark ID" on the server's output to know the queue is done.
The keyboard is a second virtual device, created at the first key or type command. It types
by key position, so the desktop's layout applies: digits and . , - are the same in most layouts.

Layout: SWL_XSCALE (Xwayland pixels per logical pixel, default 1.0) and
SWL_LOGICAL (logical desktop size "WxH") map X11 coordinates to the compositor's space.
"""
import fcntl
import math
import os
import stat
import sys
import time

from evdev import UInput, AbsInfo, ecodes as e

RANGE = 65535
BTN = {"left": e.BTN_LEFT, "right": e.BTN_RIGHT, "middle": e.BTN_MIDDLE}

# Linux input event codes (linux/input-event-codes.h)
KEYS = {"esc": 1, "escape": 1, "minus": 12, "equal": 13, "backspace": 14, "tab": 15, "enter": 28,
        "return": 28, "ctrl": 29, "semicolon": 39, "apostrophe": 40, "shift": 42, "comma": 51,
        "dot": 52, "slash": 53, "alt": 56, "space": 57, "home": 102, "up": 103, "pageup": 104,
        "left": 105, "right": 106, "end": 107, "down": 108, "pagedown": 109, "insert": 110,
        "delete": 111, "kpenter": 96, "leftbrace": 26, "rightbrace": 27, "grave": 41,
        "backslash": 43}
KEYS.update({str(d): 2 + (d - 1) % 10 for d in range(10)})
KEYS.update({f"f{n}": 58 + n for n in range(1, 11)})
KEYS.update({"f11": 87, "f12": 88})
for row, first in (("qwertyuiop", 16), ("asdfghjkl", 30), ("zxcvbnm", 44)):
    KEYS.update({c: first + i for i, c in enumerate(row)})
CHARS = {" ": "space", ".": "dot", ",": "comma", "-": "minus", "/": "slash", "=": "equal",
         ";": "semicolon", "'": "apostrophe", "\\": "backslash", "[": "leftbrace",
         "]": "rightbrace", "`": "grave"}
# characters typed with shift on a US layout
SHIFTED = {":": "semicolon", "_": "minus", "+": "equal", "?": "slash", '"': "apostrophe", "<": "comma",
           ">": "dot", "|": "backslash", "{": "leftbrace", "}": "rightbrace", "~": "grave",
           "!": "1", "@": "2", "#": "3", "$": "4", "%": "5", "^": "6", "&": "7", "*": "8", "(": "9",
           ")": "0"}


def key_codes(chord):
    """'ctrl+a' -> [29, 30]; raises KeyError for unknown names."""
    return [KEYS[name] for name in chord.lower().split("+")]


def open_command_fifo(path):
    uid = os.geteuid()
    owner = int(os.environ.get("SUDO_UID", uid)) if uid == 0 else uid
    try:
        os.mkfifo(path, 0o600)
        created = True
    except FileExistsError:
        created = False

    # Inspect the inode before opening it for I/O. Open the same inode after
    # validation so replacing the path cannot redirect the device's input.
    fd = os.open(path, os.O_PATH | os.O_NOFOLLOW)
    try:
        info = os.fstat(fd)
        expected_owner = uid if created else owner
        if not stat.S_ISFIFO(info.st_mode) or info.st_uid != expected_owner or stat.S_IMODE(info.st_mode) != 0o600:
            raise ValueError(f"{path} must be a FIFO owned by the caller with permissions 0600")
        # On Linux, opening both ends keeps the server alive between writers.
        command_fd = os.open(f"/proc/self/fd/{fd}", os.O_RDWR)
        try:
            # two servers on one FIFO would each get some of the commands
            try:
                fcntl.flock(command_fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                raise ValueError(f"another server already reads {path}") from None
            if created and owner != uid:
                os.fchown(command_fd, owner, -1)
            return os.fdopen(command_fd, "r", encoding="utf-8", errors="replace")
        except Exception:
            os.close(command_fd)
            raise
    finally:
        os.close(fd)


def serve(commands, ui, width, height, make_keyboard=None):
    keyboard = None

    def press(codes):
        nonlocal keyboard
        if keyboard is None:
            if make_keyboard is None:
                raise ValueError("no keyboard device")
            keyboard = make_keyboard()
            time.sleep(1.0)  # let the compositor pick the device up
        for code in codes:
            keyboard.write(e.EV_KEY, code, 1)
            keyboard.syn()
            time.sleep(0.02)
        for code in reversed(codes):
            keyboard.write(e.EV_KEY, code, 0)
            keyboard.syn()
            time.sleep(0.02)
        time.sleep(0.03)

    def position(x, y):
        x, y = float(x), float(y)
        if not math.isfinite(x) or not math.isfinite(y):
            raise ValueError("coordinates must be finite")
        return (
            round(max(0, min(1, x / width)) * RANGE),
            round(max(0, min(1, y / height)) * RANGE),
        )

    def move(x, y):
        ui.write(e.EV_ABS, e.ABS_X, x)
        ui.write(e.EV_ABS, e.ABS_Y, y)
        ui.syn()
        time.sleep(0.03)

    def step_to(x, y):
        ui.write(e.EV_ABS, e.ABS_X, x)
        ui.write(e.EV_ABS, e.ABS_Y, y)
        ui.syn()
        time.sleep(0.008)

    def button(b, down):
        ui.write(e.EV_KEY, b, 1 if down else 0)
        ui.syn()
        time.sleep(0.05)

    last = None  # last pointer position sent, X11 coordinates
    for line in commands:
        args = line.split()
        if not args:
            continue
        command = args[0]
        try:
            if command == "move":
                move(*position(args[1], args[2]))
                last = (float(args[1]), float(args[2]))
            elif command == "glide":
                x, y = float(args[1]), float(args[2])
                target = position(x, y)
                if last is not None:
                    steps = max(1, math.ceil(math.hypot(x - last[0], y - last[1]) / 8))
                    for step in range(1, steps):
                        fraction = step / steps
                        step_to(*position(last[0] + (x - last[0]) * fraction, last[1] + (y - last[1]) * fraction))
                move(*target)
                last = (x, y)
            elif command in ("down", "up"):
                button(BTN[args[1] if len(args) > 1 else "left"], command == "down")
            elif command in ("click", "dclick"):
                b = BTN[args[3] if command == "click" and len(args) > 3 else "left"]
                move(*position(args[1], args[2]))
                last = (float(args[1]), float(args[2]))
                for _ in range(1 if command == "click" else 2):
                    button(b, True)
                    button(b, False)
            elif command == "drag":
                b = BTN[args[5] if len(args) > 5 else "left"]
                x1, y1, x2, y2 = map(float, args[1:5])
                positions = [position(x1, y1)]
                for step in range(1, 20):
                    fraction = step / 20
                    positions.append(position(
                        x1 * (1 - fraction) + x2 * fraction,
                        y1 * (1 - fraction) + y2 * fraction,
                    ))
                positions.append(position(x2, y2))
                move(*positions[0])
                try:
                    button(b, True)
                    for coordinates in positions[1:]:
                        move(*coordinates)
                finally:
                    button(b, False)
                last = (x2, y2)
            elif command == "wheel":
                n = int(args[1])
                for _ in range(abs(n)):
                    ui.write(e.EV_REL, e.REL_WHEEL, 1 if n > 0 else -1)
                    ui.syn()
                    time.sleep(0.05)
            elif command == "key":
                for chord in args[1:]:
                    press(key_codes(chord))
            elif command == "type":
                text = line.split(None, 1)[1].rstrip("\n") if len(args) > 1 else ""
                chords = []
                for ch in text:
                    if ch in SHIFTED:
                        chords.append(["shift", SHIFTED[ch]])
                        continue
                    name = CHARS.get(ch, ch.lower())
                    chords.append(["shift", name] if ch.isalpha() and ch.isupper() else [name])
                codes = [[KEYS[n] for n in chord] for chord in chords]  # validate all before typing
                for c in codes:
                    press(c)
            elif command == "mark":
                print("mark", args[1], flush=True)
            elif command == "quit":
                return
            else:
                raise ValueError("unknown command")
        except (ValueError, KeyError, IndexError) as ex:
            print("error:", command, ex, file=sys.stderr, flush=True)


def main():
    if len(sys.argv) != 3 or sys.argv[1] != "serve":
        print(__doc__)
        return 2
    try:
        scale = float(os.environ.get("SWL_XSCALE", "1"))
        lw, lh = (int(v) for v in os.environ.get("SWL_LOGICAL", "").split("x"))
        if lw <= 0 or lh <= 0 or scale <= 0:
            raise ValueError
        width, height = lw * scale, lh * scale
        if not all(math.isfinite(size) and size > 0 for size in (width, height)):
            raise ValueError
    except (ValueError, OverflowError):
        print("Set SWL_LOGICAL to a positive WxH size and SWL_XSCALE to a positive scale.", file=sys.stderr)
        return 2

    caps = {
        e.EV_KEY: [e.BTN_LEFT, e.BTN_RIGHT, e.BTN_MIDDLE],
        e.EV_ABS: [(e.ABS_X, AbsInfo(0, 0, RANGE, 0, 0, 0)), (e.ABS_Y, AbsInfo(0, 0, RANGE, 0, 0, 0))],
        e.EV_REL: [e.REL_WHEEL],
    }
    try:
        with open_command_fifo(sys.argv[2]) as commands:
            ui = UInput(caps, name="swl-test-pointer", bustype=e.BUS_USB, vendor=0x1, product=0x1)
            keyboards = []

            def make_keyboard():
                keyboards.append(UInput({e.EV_KEY: sorted(set(KEYS.values()))}, name="swl-test-keyboard",
                                        bustype=e.BUS_USB, vendor=0x1, product=0x2))
                return keyboards[-1]

            try:
                time.sleep(1.0)  # let the compositor pick the device up
                serve(commands, ui, width, height, make_keyboard)
            finally:
                for keyboard in keyboards:
                    keyboard.close()
                ui.close()
    except (OSError, ValueError) as ex:
        print(f"vpointer: {ex}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
