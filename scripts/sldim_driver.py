#!/usr/bin/env python3
"""Drive the SOLIDWORKS Installation Manager (sldIM) through the Chrome DevTools Protocol.

sldIM draws every page in WebView2 and takes input through window.chrome.webview.postMessage
(OnHTML_BUTTON, OnHTML_RADIO, OnHTML_CHECKBOX, OnHTML_EDIT, OnHTML_LINK). The page scripts call
those functions; this driver calls them directly, so no mouse or keyboard is needed. WebView2
must run with --remote-debugging-port (scripts/03a sets it through the WebView2 policy).

  sldim_driver.py download --serial-file F [--accept-eula] [--port 9222]

Goes: Welcome ("Install on this computer") -> Serial Number -> Summary, sets Download Options
to "Download only" without the background downloader, and stops at the licence agreement
unless --accept-eula is given (the person running the script accepts the SOLIDWORKS licence
agreement by passing it; once accepted, sldIM remembers it): then it waits for the person to tick
it and press "Download Now" in the window. Then it supervises the download until it finishes.
Exit codes: 0 downloaded, 1 error page or closed before downloading, 3 sldIM went away
before finishing (it can crash mid-download under Wine; running it again resumes).
The serial number is read from a file and never printed.
"""
import argparse, json, os, re, sys, time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tests"))
import cdp  # noqa: E402

BTN_BACK, BTN_NEXT, BTN_CANCEL = 5001, 5002, 5003
BTN_BACK_TO_SUMMARY = 5012
LINK_DOWNLOAD_OPTIONS = 2
CHK_LICENSE = 999
CHK_BACKGROUND_DOWNLOADER = 796
TEXT = "document.body ? document.body.innerText : ''"
LICENSE_ACCEPTED = "document.getElementById('checkBox_%d')?.checked === true" % CHK_LICENSE


SERIAL_REJECTED = 4  # exit status: the Installation Manager refused the serial number


def log(*a):
    print("[sldim]", *a, flush=True)


class IM:
    def __init__(self, port):
        self.port = port
        self.page = None

    def close(self):
        if self.page is not None:
            self.page.close()
            self.page = None

    def connect(self, deadline):
        while self.page is None:
            try:
                target = cdp.pick(self.port, r"content\.html", timeout=min(5, cdp.remaining(deadline)))
                self.page = cdp.Page(target, port=self.port, timeout=min(5, cdp.remaining(deadline)))
            except cdp.TRANSPORT_ERRORS:
                time.sleep(min(2, cdp.remaining(deadline)))

    def read(self, js, *, deadline=None):
        if deadline is None:
            deadline = time.monotonic() + 30
        # sldIM can replace the WebView between screens. Reconnect for reads only.
        while True:
            self.connect(deadline)
            try:
                return self.page.eval(js, deadline=min(deadline, time.monotonic() + 10))
            except cdp.TRANSPORT_ERRORS:
                self.close()
                time.sleep(min(1, cdp.remaining(deadline)))

    def action(self, js, *, navigates=False):
        deadline = time.monotonic() + 15
        self.connect(deadline)
        try:
            return self.page.eval(js, deadline=deadline)
        except cdp.TRANSPORT_ERRORS:
            self.close()
            if not navigates:
                raise
            # A navigation may replace the page before it can reply. Let the following
            # page check confirm the transition, without sending the action twice.

    def text(self, *, deadline=None):
        return self.read(TEXT, deadline=deadline) or ""

    def wait_heading(self, pattern, timeout=120):
        deadline = time.monotonic() + timeout
        try:
            while True:
                title = heading(self.text(deadline=deadline))
                if re.search(pattern, title, re.I):
                    return title
                time.sleep(min(1, cdp.remaining(deadline)))
        except TimeoutError:
            raise SystemExit(f"sldIM timed out waiting for page /{pattern}/") from None

    def button(self, n):
        self.action(f"OnHTML_BUTTON({n}); 1", navigates=True)
        time.sleep(2)

    def link(self, n):
        self.action(f"OnHTML_LINK({n}); 1", navigates=True)
        time.sleep(2)

    def radio(self, index):
        self.action(f"(function(){{var r=document.querySelectorAll('input[type=radio]')[{index}];"
                    f"r.checked=true; OnHTML_RADIO(r,{index}); return 1}})()")
        time.sleep(2)

    def checkbox(self, n, state):
        self.action(f"(function(){{var c=document.getElementById('checkBox_{n}'); if(!c) return 0;"
                    f"c.checked={'true' if state else 'false'}; OnHTML_CHECKBOX(c,{n}); return 1}})()")
        time.sleep(2)


def heading(text):
    return next((line.strip() for line in text.splitlines() if line.strip()), "")


def message_box(port):
    """Text of the message box the Installation Manager shows over its page, or ""."""
    try:
        for p in cdp.pages(port):
            if "HtmlDialog" in p.get("url", ""):
                with cdp.Page(p, port=port, timeout=5) as d:
                    return d.eval(TEXT, deadline=time.monotonic() + 5) or ""
    except cdp.TRANSPORT_ERRORS + (RuntimeError,):
        pass
    return ""


def printable(text, serial):
    """Page text as one short line, without the serial number (the messages quote it)."""
    text = re.sub(r"[\s-]*".join(serial), "(serial number)", text, flags=re.I)
    return " ".join(text.split())[:300]


def serial_refused(message):
    """True if a message box says that the serial number is wrong, not that the server has a problem."""
    return bool(re.search(r"mistyped|invalid|not valid|expired", message, re.I)
                and not re.search(r"connect|server|temporary|try again", message, re.I))


def wait_after_serial(im, port, serial, timeout=300):
    """Return the heading of the page after the serial number check.
    Exit with SERIAL_REJECTED if the Installation Manager refuses the serial number."""
    start = noted = time.monotonic()
    title = ""
    while time.monotonic() - start < timeout:
        message = message_box(port)
        if message:
            log("the Installation Manager says:", printable(re.sub(r"\s*OK\s*$", "", message), serial))
            sys.exit(SERIAL_REJECTED if serial_refused(message) else 1)
        title = heading(im.text())
        if re.search(r"Summary|System Check|warning", title, re.I):
            return title
        if time.monotonic() - noted >= 30:
            noted = time.monotonic()
            log(f"still checking the serial number ({noted - start:.0f} s)")
        time.sleep(1)
    log(f"the serial number check did not finish (page: {printable(title, serial)}). "
        "Check the internet connection and try again")
    sys.exit(1)


def dismiss_reboot_warning(port):
    """sldIM warns when Windows reports a pending reboot (installers under Wine leave the marker
    behind; scripts/03a clears it with 'wineboot -r' first). OK = continue the installation."""
    try:
        for p in cdp.pages(port):
            if "HtmlDialog" in p.get("url", ""):
                deadline = time.monotonic() + 5
                with cdp.Page(p, port=port, timeout=5) as d:
                    if re.search(r"reboot is pending", d.eval(TEXT, deadline=deadline) or "", re.I):
                        d.eval("document.getElementById('Button1').click(); 1", deadline=deadline)
                        log("continued past the 'reboot pending' warning")
                        time.sleep(3)
    except cdp.TRANSPORT_ERRORS + (RuntimeError,):
        pass


def do_download(a, im):
    # Capture a baseline before connecting so earlier runs cannot prove this one finished.
    a.log_baseline = log_baseline(a.im_log_dir)
    im.connect(time.monotonic() + 120)
    dismiss_reboot_warning(a.port)
    h = im.wait_heading(r"Welcome|Serial Number|Summary", 180)
    if h.startswith("Welcome"):
        im.radio(0)                      # Install on this computer
        im.button(BTN_NEXT)
        h = im.wait_heading(r"Serial Number|Summary")
    if h.startswith("Serial Number"):
        with open(a.serial_file) as file:
            s = re.sub(r"[^a-zA-Z0-9]", "", file.read()).upper()
        if len(s) != 24:
            sys.exit("serial number file must hold 24 letters/digits")
        parts = json.dumps([s[i:i + 4] for i in range(0, 24, 4)])
        im.action("(function(p){for(var i=0;i<6;i++){var e=document.getElementById('EDIT'+i);"
                  "OnHTML_EDIT(e,i,98); e.value=p[i]; OnHTML_EDIT(e,i,99); OnHTML_EDIT(e,i,97);} return 1})(%s)" % parts)
        del parts
        im.button(BTN_NEXT)
        log("serial number entered; checking it with the server")
        h = wait_after_serial(im, a.port, s)
        if not h.startswith("Summary"):
            log("unexpected page after checking the serial number:", printable(im.text(), s))
            sys.exit(1)
        del s
    if not h.startswith("Summary"):
        log("unexpected page; see the Installation Manager")
        sys.exit(1)

    if "Download only" not in im.text():
        im.link(LINK_DOWNLOAD_OPTIONS)
        im.wait_heading(r"Download Options")
        im.radio(1)                      # Download only
        im.checkbox(CHK_BACKGROUND_DOWNLOADER, False)
        im.button(BTN_BACK_TO_SUMMARY)
        im.wait_heading(r"Summary")
    t = im.text()
    if "Download only" not in t:
        log("could not select Download only; the download was not started")
        return 1
    m = re.search(r"Estimated download size: ([^\n]+)", t)
    log("summary: download only", f"| {m.group(1)}" if m else "")

    accepted = im.read(LICENSE_ACCEPTED)
    if not accepted and not a.accept_eula:
        log("over to you: in the Installation Manager window, read the licence agreement, tick "
            "'I accept' and press 'Download Now' (or re-run with --accept-eula)")
        while True:                      # wait until the person starts the download
            time.sleep(3)
            try:
                if not heading(im.text()).startswith("Summary"):
                    break
            except cdp.TRANSPORT_ERRORS:
                if im_log_says_done(a):
                    return 0
                log("Installation Manager closed before the download started")
                return 1
        log("download started")
        return watch(im, a)
    if not accepted:
        im.checkbox(CHK_LICENSE, True)
        if not im.read(LICENSE_ACCEPTED):
            log("could not confirm the licence checkbox; the download was not started")
            return 1
    im.button(BTN_NEXT)                  # "Download Now" (same button id as Next)
    log("requested download")
    return watch(im, a, start_deadline=time.monotonic() + 120)


def log_baseline(directory):
    """Record identities and lengths so prior runs' completion messages are ignored."""
    result = {}
    if not directory or not os.path.isdir(directory):
        return result
    for root, _, files in os.walk(directory):
        for name in files:
            if not name.startswith("sldIMLog_"):
                continue
            path = os.path.join(root, name)
            try:
                stat = os.stat(path)
                result[path] = (stat.st_dev, stat.st_ino, stat.st_size)
            except OSError:
                pass
    return result


def im_log_says_done(a):
    """Check only log bytes written after this driver started, bounded to a tail."""
    current = log_baseline(a.im_log_dir)
    for path, (dev, ino, size) in current.items():
        old = a.log_baseline.get(path)
        start = old[2] if old and old[:2] == (dev, ino) and size >= old[2] else 0
        start = max(start, size - 200000)
        start += start % 2  # UTF-16LE code-unit boundary; never include baseline bytes
        try:
            with open(path, "rb") as f:
                f.seek(start)
                text = f.read(200000).decode("utf-16-le", "ignore")
        except OSError:
            continue
        if "Successfully downloaded all files" in text:
            return True
    return False


def watch(im, a, *, start_deadline=None):
    last, changed, noted = "", time.monotonic(), time.monotonic()
    while True:
        time.sleep(15)
        try:
            t = im.text()
        except cdp.TRANSPORT_ERRORS:
            if im_log_says_done(a):
                log("Installation Manager closed after downloading all files")
                return 0
            log("Installation Manager is gone (crashed?) before the download finished")
            return 3
        h = heading(t)
        if re.search(r"internal error with the download", t, re.I):
            # This page can be transient while the download is still finishing.
            if im_log_says_done(a):
                log("all files downloaded (the 'internal error' page is stale)")
                return 0
            continue
        if re.search(r"Download Complete|downloaded successfully|have been downloaded", t, re.I):
            log("finished")
            return 0
        if re.search(r"error|failed", h, re.I):
            log("download failed; see the Installation Manager")
            return 1
        if start_deadline is not None:
            if h and not h.startswith("Summary"):
                start_deadline = None
            elif time.monotonic() >= start_deadline:
                if im_log_says_done(a):
                    return 0
                log("Installation Manager stayed on Summary after Download Now")
                return 1
        pct = re.findall(r"(\d+)\s*%", t)
        progress = pct[-1] + "%" if pct else "waiting for download progress"
        now = time.monotonic()
        if progress != last:
            log(progress)
            last, changed, noted = progress, now, now
        elif now - noted >= 60:
            log(f"{progress}, still running (no change for {(now - changed) / 60:.0f} min)")
            noted = now


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["download"])
    ap.add_argument("--serial-file", required=True)
    ap.add_argument("--accept-eula", action="store_true")
    ap.add_argument("--port", type=int, default=9222)
    ap.add_argument("--im-log-dir", help="folder searched for current-run sldIMLog_*.txt completion messages")
    a = ap.parse_args()
    if not 1 <= a.port <= 65535:
        ap.error("--port must be between 1 and 65535")
    im = IM(a.port)
    try:
        sys.exit(do_download(a, im) or 0)
    except cdp.TRANSPORT_ERRORS:
        sys.exit("lost contact with the Installation Manager on the DevTools port")
    except RuntimeError:
        # A JavaScript error may contain page details or script arguments.
        sys.exit("Installation Manager could not run a DevTools command")
    finally:
        im.close()


if __name__ == "__main__":
    main()
