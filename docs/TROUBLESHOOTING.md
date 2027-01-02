# Troubleshooting

Each new SOLIDWORKS session writes its own `$SWL_DATA/logs/solidworks-<date>-<time>-<id>.log`
(`solidworks-latest.log` links to the newest). `SWL_DEBUG=1 bin/solidworks` adds `+seh,+loaddll`.
`bin/solidworks --edrawings` writes its viewer logs separately (`edrawings-latest.log`).
Build and setup logs are in the same folder. `$SWL_DATA` defaults to `~/.local/share/solidworks-linux`.

## Windows vanish or sit off-screen after the monitors slept or were unplugged

Run:

```bash
bin/sw-recover            # bring SOLIDWORKS windows and their dialogs onto the primary monitor
```

It also restores a black main window that Wine still thinks is minimized. If a window doesn't respond, the
helper reports it and continues with the others.

Patches 0013 and 0034 prevent most cases. If the launcher reports a timeout because the X server doesn't
answer its monitor query, it keeps the last saved layout.

If Wine's monitor layout itself is wrong (check with `tests/native/monitors.c`, built with mingw), save
your work if you can and restart SOLIDWORKS. `sw-recover` deliberately does not reset display settings:
doing so can persist a wrong layout.

## A second title bar under the window manager's title bar

Monitor and system DPI can disagree if Wine's DPI changed while the server was running. Save your
work, close the apps in the Wine prefix, and start SOLIDWORKS again. The launcher applies the new
DPI and restarts the server once only background services are running. Set an explicit value with
`SWL_DPI=144 bin/solidworks`.

## Empty or black graphics area

- Start once with `SWL_PERF_PIPELINE=0 bin/solidworks`. This turns off "Use Performance Pipeline 2020",
  SOLIDWORKS' newer renderer, which needs patch 0062. If that helps, please report your GPU and Mesa version.
- `UseEGL` must be `N` (`config/wine-tweaks.reg`).
- Build `tests/native/glinfo.c` using the command in its first line and run
  `bin/sw-wine wine ./glinfo.exe` to print the GPU strings Wine exposes in that process.
  The SOLIDWORKS launcher prints its own identity when it overrides these strings.
  Add `--render` to check a legacy draw and a core OpenGL 4 framebuffer blit, or run
  `tests/run-gui-smoke.sh --gl` to make the same checks in a disposable prefix on a private display.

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
clears it when the reported GPU identity changes, including after a manual GL string override or
when returning to the native driver with `SWL_GL_IDENTITY=0`.

## "The serial number is incorrect or does not exist"

SOLIDWORKS shows this at the start and closes. Enter the number again; nothing has to be reinstalled:

```bash
./install.sh --serial
```

If a licence is already active in this prefix, deactivate it first (**Help > Licenses > Deactivate**).

## "This Student Edition has expired"

SOLIDWORKS shows the activation window at the start, then this message, and closes. The licence isn't activated,
and SOLIDWORKS considers the time you can use it without activation (30 days) over. Start SOLIDWORKS again and
choose **Activate/Reactivate your product license(s)**. This uses one activation.

Don't put older copies of the prefix's registry files (`system.reg`, `user.reg`) back once SOLIDWORKS has run.
On one computer the message came about two weeks early after a test script had done that several times. It isn't
proven that this was the cause.

## Licensing: "Failed to obtain a computer identifier"

- `C:\ProgramData\FLEXnet` must exist in the prefix (`scripts/04-populate-prefix.sh` creates it).
- Wine must include patch 0009 (the system disk's serial for `PhysicalDrive0`). `tests/native/diskid.c`
  prints what licensing code sees.

The Wine prefix counts as a separate computer. **Deactivate the licence (Help > Licenses > Deactivate)
before deleting or rebuilding the prefix**, or you use up an activation.

## A click on a ribbon button does nothing

Update with `./update.sh`: older versions could ignore very short clicks of about 50 ms. If it still happens,
click a little slower, and please open an issue with your distribution, desktop and mouse or touchpad.
What is known so far is in [DEVELOPMENT.md](DEVELOPMENT.md).

## DrawCompare does nothing

DrawCompare is a separate 32-bit program. Without the Visual Basic 6 runtime
(`MSVBVM60.DLL`), its registration can fail during installation. Close SOLIDWORKS
and eDrawings, then run this from the project directory to repeat registration
using the runtime already in the prefix.

```bash
scripts/setup-drawcompare.sh
```

If the runtime is missing, use the following command **only if you agree to
Microsoft's licence terms**. It runs `winetricks -q vb6run` in the same prefix
before registering DrawCompare. This can also install shared 32-bit libraries
such as `oleaut32.dll`. The normal installer and updater skip this step.

```bash
scripts/setup-drawcompare.sh --install-vb6
```

An empty or damaged DLL beside DrawCompare can hide a working system copy.
If registration fails, look for a Wine `import_dll` error naming the library
that failed to load. If the script identifies an empty file, move it aside
and run the command again.

The script checks which executable Wine will start. If it finds a conflict,
use the `reg query` command it prints to inspect the `LocalServer32` value.
A stale 64-bit entry can take precedence over the correct 32-bit one.

After registration, restart SOLIDWORKS, open *Tools > Compare > DrawCompare*,
select two drawings and click *Compare Drawings*.

## "Operation failed due to geometric condition" on a cut made by a script

Check the angles the script passes. 2π written as `6.283185307` makes a "full" revolve stop just short of
360° and leaves a gap that later cuts can't handle. Use 2π to full precision (`6.283185307179586`).

## An add-in is missing or doesn't load

Check *Tools > Add-ins*: add-ins that are off at startup can be turned on there. The COM registrations
made during installation are logged in `$SWL_DATA/logs/swregister.log`; [STATUS.md](STATUS.md) lists
which add-ins work.

## eDrawings doesn't start, or its licence text is blank

If eDrawings reports that it cannot load `PresentationFramework.Aero2`, close the apps using the
prefix and run `./update.sh`. It restores the theme assembly from the .NET
Framework 4.8 installer in the winetricks cache when that file and `7z` are available.

If the licence text is blank when eDrawings first starts, use `bin/solidworks --edrawings` with a
working WebView2 runtime. Its startup helper asks the embedded browser to repaint after it appears.
The helper builds on first use with `x86_64-w64-mingw32-gcc`.

## A second launch failed or timed out

Opening another file from the desktop uses the SOLIDWORKS session already running or starting.
If Wine rejects a file, the launcher still tries the remaining files and reports a failure.
Check which files opened and retry only the missing ones. When run from a terminal, the launcher
prints each rejected path and its Windows error code.

The launcher waits up to three minutes for that session to respond. A timeout leaves the session
open. Look for a dialog waiting for input, then check which files opened before trying again.
If SOLIDWORKS is still starting, check `$SWL_DATA/logs/solidworks-latest.log`.

## SOLIDWORKS closed, but its process is still running

Rarely, SOLIDWORKS crashes while exiting: the log ends with `virtual_setup_exception stack overflow`
and `Unhandled page fault on execute access`. Its windows are gone, but `ps` shows
`[SLDWORKS.exe] <defunct>` with many threads, which keep its memory and the Wine server alive.
The launcher ends such a leftover session about 10 seconds after the last window has closed, or at the next
start ("ending a SOLIDWORKS session that did not exit cleanly"). To end it straight away, use
`kill -9 <pid>`, or `bin/sw-wine wineserver -k` if nothing else runs in the prefix.

Wine's own processes and the licence service end a few seconds after the last program in the prefix has
closed. If they stay, something is still open there: `bin/sw-wine winedbg --command "info proc"` lists it.

## Debug channels

| `WINEDEBUG` | Shows |
|---|---|
| `+mousebtn` | mouse button dispatch, capture changes, button key-state queries, timers on the capture window (patches 0011, 0015) |
| `+seh,+loaddll` | exceptions and DLL loading (`SWL_DEBUG=1` sets these) |
| `+relay` | every API call. SOLIDWORKS becomes so slow that timing bugs disappear: don't use it for click bugs |
