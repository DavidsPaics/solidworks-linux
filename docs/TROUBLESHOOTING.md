# Troubleshooting

Logs: every start of `bin/solidworks` writes `$SWL_DATA/logs/solidworks-<date>-<time>.log`
(`solidworks-latest.log` links to the newest). `SWL_DEBUG=1 bin/solidworks` adds `+seh,+loaddll`.
Build and setup logs are in the same folder. `$SWL_DATA` defaults to `~/.local/share/solidworks-linux`.

## Windows vanish or sit off-screen after the monitors slept or were unplugged

Patch 0013 keeps Wine's display layout while no monitor is attached, which prevents most cases. If it
still happens:

```bash
bin/sw-recover            # restore and re-show every SOLIDWORKS window on the primary monitor
```

If Wine's monitor layout itself is wrong (check with `tests/native/monitors.c`, built with mingw), save
your work if you can and restart SOLIDWORKS. `sw-recover` deliberately does not reset display settings:
doing so can persist a wrong layout.

## A second title bar under the window manager's title bar

Wine's DPI changed while a wineserver was running (monitor DPI and system DPI disagree). Close everything
running in the prefix (`bin/sw-wine wineserver -k`) and start again: the launcher applies the DPI before
the wineserver starts. Force a value with `SWL_DPI=144 bin/solidworks`.

## Black viewport

- "Use Performance Pipeline 2020" must be off (the launcher forces this unless `SWL_PERF_PIPELINE=1`).
- `UseEGL` must be `N` (`config/wine-tweaks.reg`).
- Check what SOLIDWORKS sees with `tests/native/glinfo.c`: with the launcher's GPU identity, AMD shows
  `ATI Technologies Inc.` and a `4.6.<build> Compatibility Profile Context …` version.

## RealView greyed out / "graphics card not supported"

SOLIDWORKS caches its graphics validation in `HKCU\Software\SolidWorks\AllowList\Current`. The launcher
clears it whenever the presented GPU identity changes. If you changed GL strings by hand, delete that key
(`bin/sw-wine wine reg delete 'HKCU\Software\SolidWorks\AllowList\Current' /f`) and restart.

## Licensing: "Failed to obtain a computer identifier"

- `C:\ProgramData\FLEXnet` must exist in the prefix (`scripts/04-populate-prefix.sh` creates it).
- Wine must include patch 0009 (the system disk's serial for `PhysicalDrive0`). `tests/native/diskid.c`
  prints what licensing code sees.

The Wine prefix counts as a separate computer. **Deactivate the licence (Help > Licenses > Deactivate)
before deleting or rebuilding the prefix**, or you use up an activation.

## A click on a ribbon button does nothing

Known bug: very short clicks (~50 ms) are sometimes swallowed. Click a little slower. See
[HANDOFF.md](HANDOFF.md) for the investigation so far.

## `scripts/04-populate-prefix.sh` hangs at the end

Older versions waited with `wineserver -w`, which never returns because the FlexNet service keeps
running. The current script uses `wineserver -k`.

## Debug channels

| `WINEDEBUG` | Shows |
|---|---|
| `+mousebtn` | mouse button dispatch, capture changes, button key-state queries, timers on the capture window (patches 0011, 0015) |
| `+seh,+loaddll` | exceptions and DLL loading (`SWL_DEBUG=1` sets these) |
| `+relay` | every API call. SOLIDWORKS becomes so slow that timing bugs disappear: don't use it for click bugs |

## Scripted UI testing on Wayland

XWayland under KWin ignores XTEST pointer events, so `xdotool click` does nothing. Tests use a uinput
virtual pointer instead (`sudo tests/vpointer.py serve FIFO`, then `SWL_VP_FIFO=FIFO`). It moves the
real cursor, so don't touch the mouse while a test runs. Helpers: `tests/xwin.sh` (list, screenshot,
click windows) and `tests/swui.sh` (SOLIDWORKS-specific waits and clicks).
