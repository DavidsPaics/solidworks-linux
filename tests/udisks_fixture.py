#!/usr/bin/env python3
"""Serve synthetic UDisks volumes on a private D-Bus session."""

import argparse
from pathlib import Path

from gi.repository import Gio, GLib


BUS_NAME = "org.freedesktop.UDisks2"
ROOT = "/org/freedesktop/UDisks2"
INTROSPECTION = """
<node><interface name="org.freedesktop.DBus.ObjectManager">
<method name="GetManagedObjects"><arg type="a{oa{sa{sv}}}" direction="out"/></method>
</interface></node>
"""


def add_volume(objects, name, mount, directory, serial, uuid):
    drive = f"{ROOT}/drives/{name}"
    block = f"{ROOT}/block_devices/{name}"
    device = directory / name
    device.touch()
    objects[drive] = {
        f"{BUS_NAME}.Drive": {
            "Removable": GLib.Variant("b", False),
            "Id": GLib.Variant("s", serial),
        },
    }
    objects[block] = {
        f"{BUS_NAME}.Block": {
            "Device": GLib.Variant("ay", bytes(device) + b"\0"),
            "Drive": GLib.Variant("o", drive),
            "IdUUID": GLib.Variant("s", uuid),
        },
        f"{BUS_NAME}.Filesystem": {
            "MountPoints": GLib.Variant("aay", [bytes(mount) + b"\0"]),
        },
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--system-mount", type=Path)
    parser.add_argument("--other-mount", type=Path, required=True)
    args = parser.parse_args()
    objects = {}
    if args.system_mount:
        add_volume(objects, "swl_system", args.system_mount, args.directory, "swl-test-system-disk",
                   "28e33111-2264-4d2d-ab4e-018c22ac9ed2")
    add_volume(objects, "swl_other", args.other_mount, args.directory, "swl-test-other-disk",
               "943dc158-592d-4c48-b215-6d3bcdfe7129")
    response = GLib.Variant("(a{oa{sa{sv}}})", (objects,))

    def get_objects(_connection, _sender, _path, _interface, _method, _params, invocation):
        invocation.return_value(response)
        (args.directory / "queried").touch()

    connection = Gio.bus_get_sync(Gio.BusType.SESSION, None)
    interface = Gio.DBusNodeInfo.new_for_xml(INTROSPECTION).interfaces[0]
    connection.register_object(ROOT, interface, get_objects, None, None)
    status = connection.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                                  "RequestName", GLib.Variant("(su)", (BUS_NAME, 4)),
                                  GLib.VariantType.new("(u)"), Gio.DBusCallFlags.NONE, 3000, None)
    if status.unpack() != (1,):
        raise RuntimeError(f"Could not own {BUS_NAME} on the private bus")
    (args.directory / "ready").touch()
    GLib.MainLoop().run()


if __name__ == "__main__":
    main()
