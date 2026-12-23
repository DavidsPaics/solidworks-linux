# Fixes: what is changed and why

Everything this project changes relative to stock Wine and a stock prefix, with the SOLIDWORKS
symptom each change addresses. Wine is built from upstream tag `SWL_WINE_TAG` (default `wine-11.23`,
see `lib/common.sh`) with every patch in `wine/patches/` applied in order by `scripts/02-build-wine.sh`.

## Wine source patches (`wine/patches/`)

| Patch | Component | SOLIDWORKS symptom without it | What the patch does |
|---|---|---|---|
| 0001 | win32u | PropertyManager buttons stop responding; hover/leave tracking wrong while a control holds the capture | No `WM_CAPTURECHANGED` when the capture is set again to the window that already holds it (Wine bug 27403). Mouse tracking (`TrackMouseEvent`) follows the capture window and hit-tests the window under the cursor, ignoring `HTTRANSPARENT` parts, as Windows does |
| 0002 | win32u | PropertyManager group headers drift on every repaint | `SetWindowPos(HWND_TOPMOST/NOTOPMOST)` on a child window ignores position and size, as on Windows (see user32 `test_SetWindowPos`) |
| 0003 | winex11 | Number boxes lose keyboard focus when a tooltip or suggestion list appears | Refuse focus offers for captionless popups while another window is in the foreground. Borderless windows with `WS_EX_APPWINDOW` can still accept focus offers. Re-send `_NET_ACTIVE_WINDOW` when activation moves back to a window the WM still considers pending |
| 0004 | comctl32 | A SOLIDWORKS task pane sends `HDM_LAYOUT` with a NULL pointer | `HDM_LAYOUT` with a NULL `HDLAYOUT` returns FALSE (Windows behaviour) |
| 0005 | comctl32 | Black toolbars | Toolbar erases its background when painting into a caller-supplied DC (`WM_PRINTCLIENT`, `WM_PAINT` with a DC), and fills with the class background before a parent erase (SOLIDWORKS' main frame claims the erase without painting) |
| 0006 | uxtheme | Blank check boxes on PropertyManager pages | `DrawThemeParentBackground` lets the parent paint into a private memory DC and copies it back. SOLIDWORKS calls `ReleaseDC()` on the DC it receives in `WM_PRINTCLIENT`, which otherwise disables the control's own paint DC |
| 0007 | wininet | Installation Manager and activation-server checks read no data | `InternetSetFilePointer` keeps buffered response data when seeking within it (responses sent `no-store` have no cache file to re-read) |
| 0008 | server | WebView2 pages (welcome dialog, sign-in) get painted over | Cross-process child windows are kept out of the parent's window surface, like OpenGL/Vulkan children |
| 0009, 0028 | mountmgr | FlexNet can receive the disk identity of an unrelated mounted volume | Wine associates DOS drive directories with their backing filesystem and reports the identity of the disk holding `C:` as `\\.\PhysicalDrive0`. Btrfs subvolumes on the same single-disk filesystem share that identity |
| 0010 | opengl32, win32u | RealView unavailable; graphics card reported as unsupported | `WINE_GL_VENDOR`, `WINE_GL_RENDERER`, `WINE_GL_VERSION` environment variables override the GL strings applications see. The launcher sets them to the strings the vendor's Windows driver reports (see "Launcher" below) |
| 0011 | win32u, winex11 | (diagnostics only) | `mousebtn` debug channel tracing core X button events, Win32 dispatch and capture changes. Enable with `WINEDEBUG=+mousebtn` |
| 0012 | wbemprox | Graphics card checks that read WMI disagree with the GL strings | `Win32_VideoController.AdapterCompatibility` reports the driver provider, as Windows does |
| 0013 | winex11 | SOLIDWORKS window vanishes or moves to a fake 1024×768 screen after monitors sleep/disconnect | Keep the previous display configuration while the host reports no monitor attached; the real layout comes back with the monitors |
| 0014 | msi | Installing from media (`scripts/03b`) installs wrong copies of ~300 files | Resolve source files by long name first unless the package declares short names (`msidbSumInfoSourceTypeSFN`). Trying the 8.3 name first picks the wrong file on media whose real 8.3 names differ from the File table (e.g. an administrative image on NTFS) |
| 0015 | win32u | (diagnostics only) | Extends the `mousebtn` channel: `GetKeyState`/`GetAsyncKeyState` queries for mouse buttons and timers set on the capture window. Used for the swallowed fast-click bug (see [DEVELOPMENT.md](DEVELOPMENT.md)) |
| 0016 | user32 | Placing a component from Insert Component's "Open documents" list shows an empty error box | SOLIDWORKS writes the clipboard twice in a row (`OleSetClipboard`, which doesn't retry). In between, Wine's own clipboard bridge (the `__wine_clipboard_manager` window in explorer.exe, which Windows doesn't have) often has the clipboard open, so the second open fails with `CLIPBRD_E_CANT_OPEN`. `OpenClipboard` now waits up to 2 s while that bridge holds the clipboard, letting sent messages through; any other holder still fails at once. Test: `tests/native/cliphold.c`. Found by [ezeren76neptune/solidworks-wine](https://github.com/ezeren76neptune/solidworks-wine) |
| 0017 | winex11 | The mouse-gesture wheel (right-click drag in the graphics area) has a black square around it and a black centre | SOLIDWORKS copies the screen behind the wheel (`BitBlt` from `GetDC(NULL)`) before drawing it. The XWayland root window reads as black. Wine reconstructs the requested rectangle from visible top-level X windows, bottom to top, blending layered ARGB windows with the pixels underneath. Wayland-native window contents are unavailable through the X11 driver. Non-XWayland displays use the regular screen read |
| 0018 | win32u | A maximized window with a client-drawn caption stays in place when dragged from the caption | After the pointer crosses the drag threshold, restore the normal window under the same point on the caption and continue the move. Escape restores the original maximized placement. |
| 0019 | vbscript | VBScript API tools cannot attach with `GetObject(, "SldWorks.Application")` | Resolve the ProgID and look up the object in COM's running object table. A missing object reports an error without starting SOLIDWORKS. |
| 0020 | server | Focus can remain shared after an intermediary UI thread exits | Split disconnected input groups when an attachment ends. Preserve focus sharing between threads still connected by other attachments. |
| 0021 | server | Focus can remain shared with a child window's old parent after reparenting or destruction | Give each cross-thread child window its own input attachment. Release it when the parent changes or the window ends, preserving any explicit attachment between the threads. |
| 0022 | server | The foreground window can disappear from Win32's input state when its thread attaches or detaches | Move the desktop's foreground input along with the active window and preserve its focus without changing cursor clipping. |
| 0023 | server | Mouse capture can be lost when input groups merge or remain stuck in a group after detaching | Move capture, menu, and window-move state with the window that owns capture. Clear that state from its old input group. |
| 0024 | server | A text caret can disappear after attaching its thread or remain in the old group after detaching | Move the caret, its position, and its blink and visibility state with the window that owns it. |
| 0034 | winex11 | After the screen turns off (screen lock, monitor sleep) SOLIDWORKS stays black: Wine keeps its main window minimized although KWin shows it maximized again | With the screen off KWin unmaps the window and sets WM_STATE to Iconic, and Wine minimizes it. When the screen comes back, KWin sets WM_STATE Normal while Wine is waiting for its own `_MOTIF_WM_HINTS` update, which `window_update_client_state()` waits for; the hints notification then never asked for the state to be re-read, so the restore was lost. It now posts `WM_WINE_WINDOW_STATE_CHANGED` as the WM_STATE and `_NET_WM_STATE` handlers do. Windows with a standard caption (Notepad) were not affected because they need no hints update. Test: `kscreen-doctor --dpms off`, then `--dpms on`, then `tests/native/winlist.c SOLIDWORKS` shows `iconic 0` |
| 0035 | win32u | Drawing View Palette shows only the view names, no thumbnails | SOLIDWORKS reads each rendered thumbnail back with `GetDIBits` as 8 bpp `BI_RLE8`. Wine refused compressed output, so SOLIDWORKS added a NULL bitmap. GDI on Windows compresses: the caller passes its buffer size in `biSizeImage`, GDI writes back the compressed size, and the call fails when the data does not fit ([The Old New Thing, 2009](https://devblogs.microsoft.com/oldnewthing/20090408-00/?p=18603)). Wine now converts to 4 or 8 bpp and encodes RLE4/RLE8 (runs, absolute mode, end of line, end of bitmap). Test: `tests/native/rledibits.c` |
| 0036 | win32u | View Palette thumbnails (after 0035) are coloured stripes; any OpenGL rendering into a 24 or 16 bpp, or top-down, memory DC bitmap is scrambled | Wine renders memory DCs (`PFD_DRAW_TO_BITMAP`) through a pbuffer and copied the image to and from the bitmap as 32 bpp BGRA bottom-up, whatever the bitmap's format. SOLIDWORKS renders thumbnails into an 80x64 24 bpp DIB section. The copy now uses `GL_BGR` for 24 bpp and 5-5-5 or 5-6-5 for 16 bpp, and flips rows for top-down DIBs. Test: `tests/native/glmemdc.c` |
| 0037 | winex11 | With a modal dialog open, alt-tab or a click on SOLIDWORKS in the taskbar makes the disabled main window active with the keyboard focus. The dialog loses focus, and typing goes nowhere until it is clicked | Wine adopted the window manager's `_NET_ACTIVE_WINDOW` as the foreground window even when that window was disabled. Windows activates a disabled window's last active popup instead, so Wine now uses that popup and asks the window manager to activate it. Test: `tests/run-modal-focus.sh` |
| 0038 | winex11 | Save As and Open dialogs disappear behind the main window when it is clicked or activated | SOLIDWORKS owns these dialogs with a hidden MFC frame window, which is itself owned by the main window. Wine set `WM_TRANSIENT_FOR` to that hidden, unmapped window, so KWin did not keep the dialog above the main window. Windows stacks owned windows above their owners transitively; Wine now skips hidden owners and names the first visible one. Test: `tests/run-modal-focus.sh` |
| 0039 | winex11 | A click on the title bar's minimize button (KWin's "⌄") hides the Measure window, or a dialog such as Save As, for good: no taskbar entry, and SOLIDWORKS still thinks the window is shown (with a modal dialog, SOLIDWORKS looks frozen) | KWin ignores `MWM_FUNC_MINIMIZE` and offers minimize on every window. Windows can't minimize a window without `WS_MINIMIZEBOX` from its title bar, so Wine left it visible on the Win32 side while the X window stayed iconic. Wine now maps such a window again (owned windows without a taskbar entry), unless the window manager minimized it together with its owner, and activates it again if the focus had passed to its owner. Test: `tests/run-modal-focus.sh` |
| 0040 | winex11 | An owned window that a program hides and shows again at once (and every window 0039 restores) can turn up in the taskbar | KWin removes `_NET_WM_STATE` after it has withdrawn a window. When that notification arrived after Wine had already asked to map the window again, Wine took it for a user request and dropped `_NET_WM_STATE_SKIP_TASKBAR`. Wine now keeps the wanted state while the window is withdrawn. Test: `tests/run-modal-focus.sh` |
| 0041 | comctl32 | The Measure dialog's toolbar cuts off its last button (Create Sensor), and its pin and expand buttons are laid out in the middle of the dialog | `TB_AUTOSIZE` made a `CCS_TOP` + `CCS_NOPARENTALIGN` toolbar as wide as its parent. The documented behaviour is that "the height is adjusted to the default, but the position and width remain the same". SOLIDWORKS creates these toolbars while the dialog is still narrow (205 pixels) and places the right one by its width. Test: `tests/native/toolbarsize.c` |
| 0042 | comctl32 | The Measure dialog's pin and expand buttons are invisible, so its results (the selection list, "Length: … mm") can't be shown | A themed toolbar asks its parent to paint its background with `WM_ERASEBKGND` on the toolbar's DC. SOLIDWORKS' dialog selects a clip region without its child windows into that DC and leaves it there, so Wine clipped away every button it drew afterwards. Wine now saves the DC before and restores it after. Test: `tests/native/toolbarerase.c` |
| 0043 | win32u | PropertyManager pages show pieces of old labels inside edit boxes and over other labels after their layout changes (the Hole Wizard after choosing the slot type) | SOLIDWORKS moves the page's controls in one `DeferWindowPos` batch. Windows moves a batch at once; Wine moved the windows one after the other, each copying its old pixels along. A window whose old position had just been covered by a window moved earlier in the batch copied that window's pixels, which then counted as valid and were never repainted. Such a window now repaints instead. Wine's user32 `win` and `msg` tests give the same results with and without the patch. Test: `tests/native/deferbits.c` |
| 0044 | mshtml | Simulation: New Study closed SOLIDWORKS with its crash report (fault module `mshtml:00053f15`) | Simulation fills the page of a new study through a WebBrowser control and calls `IHTMLDocument2::open` without asking for the window (NULL last argument); Wine wrote through the NULL pointer. The window pointer is now optional. Test: `tests/native/docopen.c` |
| 0045 | rpcss | After SOLIDWORKS crashed or was ended, scripts and API clients could not reach the next SOLIDWORKS ("ActiveX component can't create object", `0x800706ba`) until the whole Wine session was restarted | rpcss kept the class objects a dead server had registered and handed them out first, even after a new server registered the same class. SOLIDWORKS' background services (licensing, Flow Simulation dispatcher) keep the Wine session alive, so the stale entry stayed. rpcss now remembers the registering process and drops its classes once it has ended, as Windows does. Wine's ole32 `compobj` and `marshal` tests give the same results with and without the patch. Test: `tests/native/comstale.c` |
| 0046 | server | Material dialog: the "Select a material to Apply/Edit" message never showed, and the first material selected left the Properties page blank until something repainted it | The property pages and the message are `WS_EX_TRANSPARENT` windows above a tab control. A transparent window has to be painted after the siblings below it that need painting at the same time, because they don't clip it out. Wine did that only for `WM_PAINT` from the message loop, and only for the transparent window itself. The child walk of `UpdateWindow` / `RDW_UPDATENOW` ignored it, and the children of a transparent window didn't wait for the siblings below it. After the first selection SOLIDWORKS paints the page by itself with `RDW_UPDATENOW` while the tab control is invalid too. The page's controls then came from the message loop before the tab control, which painted over them. Wine's user32 `msg` and `win` tests give the same results with and without the patch. Test: `tests/native/siblingshow.c` |
| 0047 | winex11 | Simulation: Run This Study hung SOLIDWORKS for good ("Not Responding", blank sldProcMon window over the screen) | SOLIDWORKS creates the Mesh Progress dialog in a worker thread. The dialog is owned by a hidden popup of the UI thread, which meanwhile polls with `Sleep` until meshing is done. Showing a managed window makes its owner managed too, with a `SetWindowPos` on the owner. For an owner in another thread that is a sent message, so `CreateWindowEx` in the worker waited for the sleeping UI thread. Found with winedbg and gdb stacks of the hung process. The update is now posted (`SWP_ASYNCWINDOWPOS`). Wine's user32 `msg` and `win` tests are unchanged. Test: `tests/native/ownerthread.c` |
| 0048 | opengl32 | SOLIDWORKS quit during Save As while a Simulation animation was playing ("X Error of failed request: BadAccess, X_GLXMakeContextCurrent" in the log) | SOLIDWORKS passes a GL context between its UI thread and the Simulation animation thread and relies on `ERROR_BUSY` while the other thread has it; a probe in SOLIDWORKS shows that handoff and an `ERROR_BUSY` during the save. Wine checked the owner thread before making the context current and recorded it afterwards, without a lock, so two threads could both pass the check; the second `glXMakeContextCurrent` then raised a `BadAccess` X error, and Wine exits on X errors it doesn't expect. Wine also cleared the owner when a thread made its own context current again. The owner is now claimed atomically before the host call. Wine's opengl32 tests: same failures, one cross-process check (opengl.c:5729) passes now. Test: `tests/native/glbusy.c` (made current twice, then another thread; two threads competing for 3 s) |
| 0049 | msvidc32 | Simulation: Animate > Save as AVI file ends with "Write Error", and the main window doesn't respond until the message is closed | SOLIDWORKS compresses with Microsoft Video 1 (`msvc`) by default. Wine's msvidc32 could only decompress, so `AVIStreamSetFormat` returned `AVIERR_COMPRESSOR`. It now has an encoder for 16-bit frames (key frames only; whole 4x4 blocks, like the decoder). Test: `tests/native/msvcenc.c` |
| 0050 | win32u, opengl32 | The saved AVI is black except for the watermark, with any compressor | SOLIDWORKS renders each frame with OpenGL into a 16-bit DIB section. `ChoosePixelFormat` returned 0 for 16 color bits on a memory DC, and SOLIDWORKS doesn't check it. Windows' software renderer has r5g5b5 bitmap formats (Wine's `test_16bit_bitmap_rendering` describes them); Wine now offers them on top of its 24-bit ones. Needs 0036. Test: `tests/native/gldib16.c` |
| 0051 | win32u | Sideways scrolling (touchpad, tilt wheel) reports the wrong position | `WM_MOUSEHWHEEL` has screen coordinates, like `WM_MOUSEWHEEL`; Wine converted them to client coordinates and changed the message over non-client areas. Test: `tests/native/inputux.c` |
| 0052 | comctl32_v6 | Ctrl+Backspace does nothing in text boxes | Windows 10 1809 and later delete the previous word. Needs 0054 for the key press. Test: `inputux.c` |
| 0053 | comdlg32 | Save As opens with an empty file name; Open starts with `*.*` in front of what you type | SOLIDWORKS sets the name, then changes the box in its handler for the first `OnFolderChange` event. On Windows the dialog isn't fully set up at that point, so this has no effect. Wine now sets the name (or nothing) again after the initial navigation and selects it. Test: `tests/native/savename.c` |
| 0054 | winex11 | Ctrl+Backspace arrives as a plain backspace, which text boxes ignore while Ctrl is down | The X11 driver now gives Windows' characters for Ctrl+Backspace (0x7f) and Ctrl+Enter (line feed). Ctrl+Space also works with NumLock or CapsLock on. Test: `inputux.c` |
| 0055 | riched20 | (with 0054) Ctrl+Backspace would insert a box character in rich-edit controls such as the Modify box | The character is ignored; the key press already deletes the word |
| 0056 | shell32 | File names and dates are cut off in the Open and Save As lists | Left-aligned names, types and dates, with widths that show a full date in the default dialog size |
| 0057 | comctl32_v6 | Material dialog: a black bar under the search box | SOLIDWORKS fills that area with the material tree's `TVM_GETBKCOLOR`. A v6 tree view on Windows 11 returns the colour it uses; Wine returned -1, which paints black (on Windows too). Test: `tests/native/dlghost.c` |
| 0058 | comdlg32 | Open dialog: Quick Filter, Mode, Configuration, Display State and References are missing | SOLIDWORKS makes room for its controls by shrinking the `DUIViewWndClassName` and `DirectUIHWND` windows around the file list, in `WM_SIZE` after the first `OnFolderChange` event. Wine had neither window and sent no such message. Test: `tests/native/dlghost.c` |
| 0059 | comdlg32 | Save As has no "Save as copy", prefix or suffix options; broken borders and blank buttons after resizing the Open or Save As dialog | SOLIDWORKS anchors its options on an empty-titled `ToolbarWindow32` (the "Hide Folders" toggle on Windows) and shortens `DUIViewWndClassName` to make room for them. Wine's Save dialog now has that anchor, and its file name and type rows stay at the bottom of `DUIViewWndClassName`, as on Windows. The bottom area is repainted after each layout change. Test: `tests/native/savebar.c` |
| 0060 | comdlg32, winex11, comctl32 | The Open and Save As dialogs are light on a dark desktop | On Windows these dialogs follow the system's dark mode. Wine has no dark theme, and SOLIDWORKS adds its own controls, so the finished dialog is converted when it goes to the screen: brightness is reversed, hues are kept. Its menus and drop-down lists are included; other windows are not affected. `bin/solidworks` reads the desktop's setting at each start and stores it in `HKCU\Software\Wine\File Dialogs`; `SWL_THEME=light` or `dark` overrides it |
| 0061 | comdlg32 | Pressing Enter twice in Save As replaces an existing file | In "File already exists. Do you want to replace it?", Wine preselected Yes. No is now the default, as on Windows. Test: `tests/native/overwrite.c` |
| 0062 | opengl32 | SOLIDWORKS' newer renderer ("Use Performance Pipeline 2020") shows an empty graphics area; the older one draws streaks on cylinders | The new renderer asks for a pixel format with an accumulation buffer and copying swaps. Drivers on Windows have those, Mesa doesn't, so Wine returned no format; SOLIDWORKS doesn't check and drew without an OpenGL context. If the strict search finds nothing and no format has an accumulation buffer, Wine now searches again without the two extras. Test: `tests/native/glformat.c` |
| 0063 | ntdll | In a long session SOLIDWORKS uses more and more threads and file descriptors | Wine counted cancelled thread pool callbacks as busy workers for good. SOLIDWORKS' graphics library cancels the rest of its work after each parallel calculation, so after a while nearly every small task started a new thread, up to 500. The counter now goes down when a callback is cancelled. Test: `tests/native/poolcancel.c` |
| 0064 | server, win32u | SOLIDWORKS uses a lot of processor time while the mouse moves, and some even when idle | SOLIDWORKS walks through all its windows with `GetWindow` very often: about 34,000 calls while the mouse crosses the model once. On Windows that only reads memory; Wine asked its server process each time. The server now keeps the links between windows in memory that programs can read directly, so a call takes about 0.06 µs instead of 5 µs. Test: `tests/native/wintree.c` |
| 0065 | combase | SOLIDWORKS freezes for good while it opens a document | SOLIDWORKS loads documents on a second thread, which ends without giving back the main thread's COM objects. Wine then asked the main thread to release them and waited without a limit, while it held the lock that protects the list of loaded libraries. If the main thread needed that lock at the same moment, for example to run a window hook, both waited forever. Wine now waits for at most 200 ms; the objects are released even if the main thread answers later. Test: `tests/native/comdetach.c` |
| 0066 | win32u | Text in SOLIDWORKS sits in the wrong place: gaps in values, headings underlined too far, labels off center | Wine measured text with other font hinting than it drew it with. Tahoma, the font of SOLIDWORKS' interface, was measured up to 13 % too wide. Wine now measures with the hinting it draws with. Test: `tests/native/textwidth.c` |
| 0067 | user32 | Underlined letters in PropertyManager headings that Windows doesn't underline | `DrawText` ignored `DT_HIDEPREFIX` and `DT_PREFIXONLY`. Test: `tests/native/textwidth.c` |
| 0068 | win32u | A black line beside the arrow of SOLIDWORKS' large tooltips | Where a strip of a shaped window lies within eight pixels of the mask (one byte), Wine showed the pixels to the right of the strip instead of the strip. Test: `tests/native/shapemask.c` |
| 0069 | comctl32 | Enter does nothing in the Animation Wizard | The hidden Finish button was the default button when the wizard opened, and SOLIDWORKS catches the message with which Wine changes that. Next is now the default from the start, as on Windows. Test: `tests/native/wizdefault.c` |
| 0070 | winex11 | SOLIDWORKS freezes for good when a part file is dropped on an open part | It asks "Are you trying to make a derived part?" while it handles the drop. Wine handled the drop inside its X11 event handler, where no other X11 events are processed, so the question stayed empty and never got a click or a key. The drop is now handled afterwards, through a posted message. Test: `tests/native/test_drop_dialog.c` with `xdnd_drop.c`. |
| 0071 | windowscodecs | The first document of a session opens slowly | Wine searched the registry for all image decoders and metadata readers again for every PNG file: 230 wineserver round trips for a small icon, and SOLIDWORKS loads thousands of icons with the first document. The lists are now kept until the registry key changes. Test: `tests/native/test_codec_cache.c`. |
| 0072 | comctl32 | The same | A long image list that is filled one image at a time was copied again every few images. Lists with 64 images or more now grow by a quarter. Test: `tests/native/test_imagelist_growth.c`. |
| 0073 | comdlg32 | File → Print → Page Setup says "Invalid parameter." and has no paper sizes | SOLIDWORKS reads the paper sizes when its hook gets `WM_INITDIALOG`. Wine called the hook before it filled in the dialog; Windows does it the other way round. Test: `tests/native/test_page_setup_hook.c`. |
| 0074 | mshtml | The first short click on a button does nothing, and the mouse capture stays stuck | While a button is down, SOLIDWORKS reads the mouse in a loop of its own. Gecko, the browser engine of Wine, takes messages out of the queue before each of its events, and took the button release that SOLIDWORKS was waiting for. It now leaves the queue to the application, and lets waiting input, painting and timers go first. Test: `tests/native/test_browser_messages.c`. |
| 0075 | win32u | The Measure and Add-Ins windows have an old-fashioned title bar instead of the desktop's | SOLIDWORKS makes them resizable (`WS_THICKFRAME`) after they were created, without `SWP_FRAMECHANGED`. In Wine the resizable frame is one pixel wider than the fixed one, so it took the content for a self-drawn frame. On Windows both have the same size. Test: `tests/native/test_late_frame.c` in `tests/run-x11-ui-smoke.sh`. |
| 0076 | winex11 | The close button of the Measure window is missing in KDE | KWin adds a maximize button when a visible window becomes resizable, but its Breeze title bar (seen with 6.8.4) pushes the close button out of the window until the width changes. The width now changes by one pixel for a moment. |
| 0077 | windowscodecs | The first document of a session opens slowly | Patch 0071 asked the wineserver for every search whether the list of image decoders had changed. It now gets a notification when that happens. Loading a small PNG icon takes about 28 µs instead of 40. Test: `tests/native/test_codec_cache.c`. |
| 0078 | winemapi | File → Send To opens the mail program, which says that the file does not exist | SOLIDWORKS deletes its temporary file as soon as `MAPISendMail` returns, while the mail program is still starting. It now gets a copy, which also has the name of the document instead of `SW3B0C.tmp`. Copies are removed after a day, when the next mail is sent. Test: `tests/run-mail-smoke.sh`. |
| 0079 | user32 | Esc answers questions that have no Cancel button | In message boxes with only OK, Esc now returns OK. In "Yes, No" and "Abort, Retry, Ignore" it does nothing, like the close button. Wine returned Cancel in all of them, which applications don't expect. SOLIDWORKS' own messages are task dialogs and don't change. Test: `tests/native/test_message_box_cancel.c`. |
| 0080 | dwrite | .NET windows draw a box instead of "-" | They need a font with the name Segoe UI. Font replacements in the registry also change the ribbon and the menus, so DirectWrite now has a list of its own. `scripts/04-populate-prefix.sh` fills it, see [Media install](#media-install-scripts03b-install-from-mediash). |

0011 and 0015 add diagnostic output through `TRACE_(mousebtn)` when the channel is enabled.

Several of the UI patches re-implement, as Wine source changes, fixes whose analysis was first published
by [ezeren76neptune/solidworks-wine](https://github.com/ezeren76neptune/solidworks-wine) (which patches
Wine binaries at runtime instead; its `docs/FIXES.md` has the original analysis).

## Prefix settings (`config/wine-tweaks.reg`, imported by `scripts/04-populate-prefix.sh`)

| Setting | Why |
|---|---|
| `X11 Driver\UseEGL = N` | GLX instead of EGL: the EGL backend gave black or hung viewports |
| `WineDbg\ShowCrashDialog = 0` | No winedbg pop-ups; crashes are in the launcher log |
| `Avalon.Graphics\DisableHWAcceleration = 1` | WPF parts of the UI and eDrawings render black through Direct3D 9 under Wine; software rendering works |
| WebView2 `AdditionalBrowserArguments` policy: `--no-sandbox --disable-gpu --disable-gpu-compositing` | The WebView2 sandbox and GPU process don't work under Wine. It has to be a machine policy: SOLIDWORKS' `WebView2Loader` ignores `WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS` |
| `AppDefaults\msedgewebview2.exe\Version = win7` | WebView2 runs with the Windows version set to 7, part of the WebView2 setup above. As Windows 10, Chromium composites into layered "Intermediate D3D Window" children that Wine never shows (white or black page); as Windows 7 it draws its own window with GDI. `swl_webview2_args` sets it too, so the Installation Manager has it before `04-populate-prefix.sh` runs |
| .NET `Release = 0x82348` (4.8.1) | SOLIDWORKS asks for 4.8.1; winetricks installs 4.8, which runs everything needed |
| `Policies\Explorer\NoRecentDocsHistory = 1` | SOLIDWORKS calls `SHAddToRecentDocs` on every open and save, and Wine adds a new numbered shortcut each time (`part.SLDPRT.lnk`, `part.SLDPRT (2).lnk`, …), next to the document when it can't resolve the Recent folder. SOLIDWORKS' own recent-files list is separate and keeps working |
| `Control Panel\Colors` | The system colours of Windows 10 and 11, read from a real PC. Wine's theme sets 20 of them differently, and SOLIDWORKS uses them for tool window titles, selections and dialogs: the title of the "Isolate" bar was light grey on grey. `InfoWindow` is white instead of Windows' light yellow, because Windows' theme draws tooltips white and Wine uses the system colour |

`scripts/03-setup-prefix.sh` adds `PresentationFramework.Aero2`, the Windows 8+ WPF theme assembly, which
the .NET 4.8 from winetricks lacks and eDrawings needs. Microsoft's signed copy is taken from the
Windows 10 package inside the cached .NET 4.8 installer.

`scripts/04-populate-prefix.sh` also creates `C:\ProgramData\FLEXnet`. Dassault's installer
(`FNP_Act_Installer`) normally creates it, and the FlexNet client refuses to compute a computer
identifier without it.

## Launcher (`bin/solidworks`, functions in `lib/common.sh`)

Applied on every start:

| Function | What and why |
|---|---|
| `swl_check_screen_layout` | The wineserver keeps the screen layout it saw at its start, and the licence and Flow services keep it running after SOLIDWORKS closes. After a monitor change, or a suspend that changed XWayland's screen size, SOLIDWORKS started with the old layout: half off screen, partly black, clicks in the wrong place. The launcher records the layout (`xrandr --listmonitors`) separately for each prefix and restarts its idle wineserver when the layout changes. If a program other than those services runs in the prefix, it only warns |
| `swl_sync_dpi` | Sets Wine's `LogPixels` to the desktop's `Xft.dpi` (e.g. 168 at 175 % in KDE) so the UI has the same physical size as other apps. The value is read from `user.reg` without starting Wine, and the wineserver is restarted only if nothing else runs in the prefix: changing DPI under a running wineserver leaves monitor and system DPI inconsistent, which shows as a **double title bar** (Wine's own caption under the WM's). `SWL_DPI` overrides |
| `swl_gl_identity` | Exports `WINE_GL_VENDOR/RENDERER/VERSION` (patch 0010) so the GPU looks like it does on Windows. AMD: `ATI Technologies Inc.`, the renderer without Mesa's `(radeonsi, …)` suffix, and a `GL_VERSION` in the Windows driver's format (`4.6.<build> Compatibility Profile Context …`). SOLIDWORKS matches `4.6.<build>` against its allow-list; plain `4.6.0` does not qualify. Intel: `Intel`. NVIDIA: nothing to change. Clears `HKCU\Software\SolidWorks\AllowList\Current` whenever the presented identity changes, because SOLIDWORKS caches its graphics validation there. `SWL_GL_IDENTITY=0` disables automatic overrides; `SWL_AMD_GL_VERSION` changes the version string |
| `swl_realview` | Adds the usual `AllowList\Gl2Shaders\<family>\<renderer>` entry for the detected GPU, as people do on Windows for non-certified cards. `SWL_REALVIEW=0` skips it |
| `swl_sw_settings` | Turns "Use Performance Pipeline 2020" on once if the installed Wine has patch 0062; after that the option in SOLIDWORKS decides. With an older Wine it stays off, because the graphics area would be empty. `SWL_PERF_PIPELINE=0` or `1` sets it |
| `swl_remove_old_icons` | SOLIDWORKS unpacks about 800 icons into the Temp folder in each session and deletes them when it exits, but not when it crashes. Wine compares each new file name with every file of the folder: with 8000 old icons a temporary file took 2 ms instead of 0.06 ms. The launcher deletes such icons when they are older than a day and no Windows program runs. |

## Launcher and environment (`lib/common.sh`, applied to every script)

| Setting | Why |
|---|---|
| `swl_select_gpu`: on hybrid laptops (NVIDIA + Intel/AMD), hide NVIDIA's Vulkan ICD and EGL/GLX vendor libraries (`VK_DRIVER_FILES`, `__EGL_VENDOR_LIBRARY_FILENAMES`, `__GLX_VENDOR_LIBRARY_NAME=mesa`) | Wine's `explorer.exe` loads every Vulkan ICD and EGL vendor library; NVIDIA's open `/dev/nvidia0` and keep a runtime-suspended dGPU awake as long as the prefix runs. `SWL_GPU=nvidia` renders on the NVIDIA GPU (PRIME offload), `SWL_GPU=all` changes nothing. Not applied on single-GPU machines |
| `swl_select_gpu` also sets `CUDA_VISIBLE_DEVICES=` (empty) on hybrid laptops | GStreamer's nvcodec plugin, loaded into Wine processes by winegstreamer (see the next row), opens `/dev/nvidia0` through libcuda and keeps it open, so the dGPU stayed awake until SOLIDWORKS exited. Windows programs can't use CUDA under Wine anyway (no `nvcuda.dll`) |
| `GST_REGISTRY_1_0` = `$SWL_DATA/gstreamer-registry.x86_64.bin`, refreshed by `bin/solidworks` (`swl_gst_registry`) | winegstreamer starts GStreamer with the registry fork disabled, so an out-of-date plugin cache made it load all ~240 plugins into SOLIDWORKS to rescan them (seen when the Simulation animation's AVI Options dialog enumerated codecs: several seconds, and nvcodec woke the dGPU). Wine gets its own cache because its entries differ from the desktop's (CUDA hidden, its own Vulkan drivers) and the two would keep invalidating each other's. The launcher brings it up to date before Wine starts, through GStreamer's plugin-scanner helper process: 0.07 s when nothing changed |
| `WINEDLLOVERRIDES=winemenubuilder.exe=d` | Otherwise every installer shortcut becomes a desktop-menu entry that starts the program with the system Wine. `bin/solidworks --install-desktop` adds one correct entry (and the `.sldprt`/`.sldasm`/`.slddrw` associations) |
| `swl_webview2_args` | Sets the WebView2 browser-arguments policy and the `win7` version for `msedgewebview2.exe`; with `SWL_WEBVIEW2_DEBUG_PORT` it adds a DevTools port, which `scripts/03a` uses to drive the Installation Manager |

## Downloading with the Installation Manager (`scripts/03a-download-media.sh`, `scripts/sldim_driver.py`)

`SolidWorksSetup2026.exe` is a self-extracting zip holding the Installation Manager (`sldIM.exe`) and a
WebView2 runtime installer. sldIM draws every page in WebView2 and takes input through
`chrome.webview.postMessage`; the driver calls the page's own functions (`OnHTML_BUTTON`, `OnHTML_RADIO`,
`OnHTML_EDIT`, …) over the Chrome DevTools Protocol, so no mouse is needed.
The downloader checks that port 9222 is free on `127.0.0.1` before unpacking or starting sldIM.
Set `SWL_WEBVIEW2_DEBUG_PORT` to another free port if needed. The driver connects directly to that
endpoint for discovery and page control.
The WebSocket client omits the browser Origin header, so WebView2 can keep its default
origin checks on the debugging port.
One download can use a prefix at a time. Close running Windows programs before the download
so the simulated reboot can finish safely.

| Step | Why |
|---|---|
| install the bundled WebView2 runtime, then `wineboot -r` | sldIM needs WebView2; the runtime installer (and .NET) leave a "reboot pending" marker that makes sldIM warn before starting. Wine's simulated reboot clears it (the driver also continues past the warning) |
| "Install on this computer" → serial → Download Options: "Download only", no background downloader | The files are installed by `scripts/03b` with the table changes below, not by sldIM's own msiexec run |
| licence agreement | Never ticked by the script unless `--accept-eula` is given: the person running it ticks it in the window. sldIM remembers the acceptance for later runs |
| up to 4 attempts | sldIM crashed once at ~65 % (NULL read in 32-bit code, not reproduced with tracing). A new run verifies finished files by checksum and continues. The script closes the Installation Manager process tree after each attempt and on cancellation. |
| "internal error with the download process" page ignored when sldIM's log says all files were downloaded | That page appears when a completeness check runs while files are still arriving |
| Wine's IE cache (`INetCache`) emptied after success, while the prefix is idle | sldIM downloads through urlmon/WinINet, which keeps a second copy of every file in the cache (~9 GB) |

## Media install (`scripts/03b-install-from-media.sh`)

Understands both the Installation Manager's download folder (`swwi/data/solidworks.msi`, `PreReqs/`, one
folder per product) and an administrative image (`SOLIDWORKS/SolidWorks.Msi`). Default products: CEF,
Login Manager, VBA 7.1, SOLIDWORKS, eDrawings, Flow Simulation and Plastics, as far as the media has them
(`SWL_ADDINS=0` or `install.sh --no-addins` leaves out the last two). If a default product other than
SOLIDWORKS fails to install, the script warns and continues. The others are installed when named on the
command line (`cam exchange marketplace visualize`).

Changes applied to a copy of the SOLIDWORKS MSI with `msibuild`, and how it is run:

- `InstallSpatialIOP` is disabled. It unpacks `spatialiop.zip` through the Windows shell's zip-folder API,
  which Wine lacks; the script unpacks the zip with 7-Zip afterwards.
- SOLIDWORKS' own deferred custom actions (`SWRegistration`, `SldToolboxUpdater`, `run_ActivationHooksInsert`,
  `Run_SwLicServInstOEM`, …) get the "continue on error" flag (+64): some `regsvr32` registrations fail
  under Wine, and licensing setup is finished by `scripts/04-populate-prefix.sh --no-copy`.
- `ADDLOCAL` is an explicit list of every feature, not `ALL`: the MSI's `set_InstallDesktopExtra` action
  appends `,i386_Treehouse` to `ADDLOCAL`, and Wine's msi treats `ALL` as "everything" only when it is the
  whole value. `ALL,i386_Treehouse` selects nothing, and the install "succeeds" in seconds without copying a
  file. (The Installation Manager passes a feature list as well.)
- `INSTALLDIR` and `TOOLBOXFOLDER` are Property-table rows (`C:\Program Files\SOLIDWORKS Corp\SOLIDWORKS\`,
  `C:\SOLIDWORKS Data`, the Installation Manager's defaults; the MSI's own are `C:\Program Files\SOLIDWORKS`
  and a relative `SOLIDWORKS Data`). On the command line they would fail: Wine passes an argument with
  spaces to msiexec quoted as a whole (`"INSTALLDIR=C:\…"`), which msiexec rejects (error 1639).
- MSI logs can contain the serial number and a derived 16-digit form. Each run writes the full
  log to a private directory and keeps the outcome summary. Set `SWL_KEEP_MSI_LOG=1` to also keep
  the full log with mode `0600`.
- A failed core MSI stops installation even when the prefix already has `SLDWORKS.exe`. MSI
  outcomes that indicate a successful install with a pending restart still allow setup to continue.
- Toolbox: `SldToolboxUpdater` is disabled in the MSI and `sldtoolboxupdater.exe` is run afterwards to
  unpack the Toolbox standards into `C:\SOLIDWORKS Data`. Under Wine it never exits (after unpacking it
  waits in a WPF window that is never shown), so the script stops it once its index file exists and
  the folder has stopped growing.

Add-ins get, in their staged MSI: `SWFOUND=1` (set by the Installation Manager; without it the
`SWNotFound` action ends the install), their own `INSTALLDIR` under `SOLIDWORKS Corp` (without it Flow
Simulation's InstallShield action points at the SOLIDWORKS folder and refuses), and "continue on error"
on deferred `SwInst` actions and `/RegServer` EXEs.

After installing, `scripts/swregister.py` redoes the registrations in each MSI's `SWRegSvr`, `SWRegAsm`
and `SWRegTlb` tables, because SOLIDWORKS' own `SWRegistration` action fails part-way under Wine:

- `regsvr32` and `RegAsm /codebase` with the SOLIDWORKS folder on the DLL path (`WINEPATH`); x86-only
  assemblies with the 32-bit RegAsm.
- Windows Installer supplies the installed paths for component IDs, including custom destinations.
  Unselected components are skipped even when another copy of their DLL exists in the prefix.
- Type libraries for win64 as well (the MSI registers them for win32 only). The script builds
  `scripts/swregister-helper.c` with the 64-bit MinGW compiler for component lookup and type-library
  registration.
- Simulation's COM class and its entry in `HKLM\Software\SolidWorks\SOLIDWORKS 2026\Applications`, because
  its own `DllRegisterServer` needs a running SOLIDWORKS. The MSI usually writes both already.

Until 2026-12-22 the script also wrote entries for Simulation (under a class ID that does not exist on
Windows), Motion and Toolbox Library in `HKLM\Software\SolidWorks\AddIns`, so *Tools > Add-ins* listed them
two or three times. `config/wine-tweaks.reg` removes those entries; rerunning `install.sh` applies it. The
remaining entries match a Windows installation.

`scripts/04-populate-prefix.sh --no-copy` also substitutes Tahoma for Segoe UI when the prefix has no Segoe UI
font (installer route: no Windows to copy fonts from); otherwise some panes fall back to a serif font. .NET
windows and web pages use DirectWrite, which has a list of its own since patch 0080
(`HKCU\Software\Wine\DirectWrite\Replacements`). There Segoe UI becomes Arial: without an entry .NET windows
drew a box instead of every "-", for example in *File > Share*, and Wine's bold Tahoma has a thin "fi".
