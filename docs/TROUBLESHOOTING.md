# Troubleshooting

Logs: every launch of `bin/solidworks` writes its own `$SWL_DATA/logs/solidworks-<date>-<time>-<id>.log`
(`solidworks-latest.log` links to the newest). `SWL_DEBUG=1 bin/solidworks` adds `+seh,+loaddll`.
`bin/solidworks --edrawings` writes its viewer logs separately (`edrawings-latest.log`).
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

Monitor and system DPI can disagree if Wine's DPI changed while the server was running. Save your
work, close the apps in the Wine prefix, and start SOLIDWORKS again. The launcher applies the new
DPI and restarts the server once only background services are running. Set an explicit value with
`SWL_DPI=144 bin/solidworks`.

## Black viewport

- "Use Performance Pipeline 2020" must be off (the launcher forces this unless `SWL_PERF_PIPELINE=1`).
- `UseEGL` must be `N` (`config/wine-tweaks.reg`).
- Check what SOLIDWORKS sees with `tests/native/glinfo.c`: with the launcher's GPU identity, AMD shows
  `ATI Technologies Inc.` and a `4.6.<build> Compatibility Profile Context …` version.

## The Installation Manager or sign-in needs WebView2

The launchers can use an unpacked x64 Fixed Version Runtime when the bundled WebView2 installer
stalls or the media has no runtime. Set `SWL_WEBVIEW2_DIR` to the Linux directory that contains
`msedgewebview2.exe`. [Microsoft's WebView2 Runtime downloads](https://developer.microsoft.com/en-us/microsoft-edge/webview2/#download)

```bash
SWL_WEBVIEW2_DIR="/path/to/WebView2 runtime" ./install.sh --media "/path/to/media"
```

Setup remembers the folder in the Wine prefix for future launches. For an existing installation,
you can also set `SWL_WEBVIEW2_DIR` when running `bin/solidworks`. The Installation Manager's
download route checks for an installed Evergreen runtime even when it uses a fixed browser.
If the Evergreen installer stalls, use an existing media folder with `install.sh --media` and
the fixed runtime. Setup gives the bundled Evergreen installer five minutes by default.
Change its limit with `SWL_WEBVIEW2_INSTALL_TIMEOUT`.

## RealView greyed out / "graphics card not supported"

SOLIDWORKS caches its graphics validation in `HKCU\Software\SolidWorks\AllowList\Current`. The launcher
clears it when the detected GPU identity changes, including when switching back to a native driver identity
after using an override. If you changed GL strings by hand, delete that key
(`bin/sw-wine wine reg delete 'HKCU\Software\SolidWorks\AllowList\Current' /f`) and restart.

## Licensing: "Failed to obtain a computer identifier"

- `C:\ProgramData\FLEXnet` must exist in the prefix (`scripts/04-populate-prefix.sh` creates it).
- Wine must include patch 0009 (the system disk's serial for `PhysicalDrive0`). `tests/native/diskid.c`
  prints what licensing code sees.

The Wine prefix counts as a separate computer. **Deactivate the licence (Help > Licenses > Deactivate)
before deleting or rebuilding the prefix**, or you use up an activation.

## A click on a ribbon button does nothing

Known bug: very short clicks (~50 ms) are sometimes ignored. Click a little slower. The investigation
so far is in [DEVELOPMENT.md](DEVELOPMENT.md).

## "Operation failed due to geometric condition" on a cut made by a script

Check the angles the script passes. 2π written as `6.283185307` makes a "full" revolve stop just short of
360° and leaves a gap that later cuts can't handle. Use 2π to full precision (`6.283185307179586`).

## An add-in is missing or doesn't load

Check *Tools > Add-ins*: add-ins that are off at startup can be turned on there. The COM registrations
made during installation are logged in `$SWL_DATA/logs/swregister.log`; [STATUS.md](STATUS.md) lists
which add-ins work.

If eDrawings reports that it cannot load `PresentationFramework.Aero2`, close the apps using the
prefix and run `scripts/03-setup-prefix.sh` again. It restores the theme assembly from the .NET
Framework 4.8 installer in the winetricks cache when that file and `7z` are available.

If the license text is blank when eDrawings first starts, use `bin/solidworks --edrawings` with a
working WebView2 runtime. Its startup helper asks the embedded browser to repaint after it appears.
The helper builds on first use with `x86_64-w64-mingw32-gcc`.

## Debug channels

| `WINEDEBUG` | Shows |
|---|---|
| `+mousebtn` | mouse button dispatch, capture changes, button key-state queries, timers on the capture window (patches 0011, 0015) |
| `+seh,+loaddll` | exceptions and DLL loading (`SWL_DEBUG=1` sets these) |
| `+relay` | every API call. SOLIDWORKS becomes so slow that timing bugs disappear: don't use it for click bugs |
