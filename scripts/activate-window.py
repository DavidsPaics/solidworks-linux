#!/usr/bin/env python3
"""Bring an X11 window to the front:  activate-window.py WINDOW_ID

Window managers don't let a program in the background take the focus, so SetForegroundWindow in Wine only
makes the taskbar entry blink. This asks in the way a taskbar does (_NET_ACTIVE_WINDOW, source 2)."""

import ctypes
import sys


class ClientMessage(ctypes.Structure):
    _fields_ = [("type", ctypes.c_int), ("serial", ctypes.c_ulong), ("send_event", ctypes.c_int),
                ("display", ctypes.c_void_p), ("window", ctypes.c_ulong), ("message_type", ctypes.c_ulong),
                ("format", ctypes.c_int), ("data", ctypes.c_long * 5), ("padding", ctypes.c_long * 24)]


def main():
    window = int(sys.argv[1], 16)
    x11 = ctypes.CDLL("libX11.so.6")
    x11.XOpenDisplay.restype = ctypes.c_void_p
    x11.XDefaultRootWindow.restype = x11.XInternAtom.restype = ctypes.c_ulong
    x11.XDefaultRootWindow.argtypes = x11.XCloseDisplay.argtypes = [ctypes.c_void_p]
    x11.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
    x11.XSendEvent.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_long, ctypes.c_void_p]
    display = x11.XOpenDisplay(None)
    if not display:
        sys.exit("no X display")
    event = ClientMessage(type=33, window=window, format=32,    # ClientMessage
                          message_type=x11.XInternAtom(display, b"_NET_ACTIVE_WINDOW", 0))
    event.data[0] = 2
    redirect_and_notify = 1 << 20 | 1 << 19
    x11.XSendEvent(display, x11.XDefaultRootWindow(display), 0, redirect_and_notify, ctypes.byref(event))
    x11.XCloseDisplay(display)


if __name__ == "__main__":
    main()
