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


def log(*a):
    print("[sldim]", *a, flush=True)


class IM:
    def __init__(self, port):
        self.port = port
        self.page = None

    def connect(self, timeout=120):
        end = time.time() + timeout
        while time.time() < end:
            try:
                self.page = cdp.Page(cdp.pick(self.port, r"content\.html"))
                return
            except (SystemExit, OSError, Exception):
                time.sleep(2)
        sys.exit("sldIM page not reachable on the DevTools port")

    def eval(self, js):
        # sldIM replaces the page (and sometimes the WebView) on every step: reconnect on failure
        for _ in range(5):
            try:
                return self.page.eval(js)
            except Exception:
                time.sleep(2)
                self.connect()
        return self.page.eval(js)

    def text(self):
        return self.eval("document.body ? document.body.innerText : ''") or ""

    def heading(self):
        t = [l.strip() for l in self.text().splitlines() if l.strip()]
        return t[0] if t else ""

    def wait_heading(self, pattern, timeout=120):
        end = time.time() + timeout
        while time.time() < end:
            h = self.heading()
            if re.search(pattern, h, re.I):
                return h
            time.sleep(1)
        sys.exit(f"timeout waiting for page /{pattern}/ (at '{self.heading()}')")

    def button(self, n):
        self.eval(f"OnHTML_BUTTON({n}); 1")
        time.sleep(2)

    def link(self, n):
        self.eval(f"OnHTML_LINK({n}); 1")
        time.sleep(2)

    def radio(self, index):
        self.eval(f"(function(){{var r=document.querySelectorAll('input[type=radio]')[{index}];"
                  f"r.checked=true; OnHTML_RADIO(r,{index}); return 1}})()")
        time.sleep(2)

    def checkbox(self, n, state):
        self.eval(f"(function(){{var c=document.getElementById('checkBox_{n}'); if(!c) return 0;"
                  f"c.checked={'true' if state else 'false'}; OnHTML_CHECKBOX(c,{n}); return 1}})()")
        time.sleep(2)


def dismiss_reboot_warning(port):
    """sldIM warns when Windows reports a pending reboot (installers under Wine leave the marker
    behind; scripts/03a clears it with 'wineboot -r' first). OK = continue the installation."""
    try:
        for p in cdp.pages(port):
            if "HtmlDialog" in p.get("url", ""):
                d = cdp.Page(p)
                if re.search(r"reboot is pending", d.eval("document.body.innerText") or "", re.I):
                    d.eval("document.getElementById('Button1').click(); 1")
                    log("continued past the 'reboot pending' warning")
                    time.sleep(3)
    except Exception:
        pass


def do_download(a):
    # Capture a baseline before connecting so earlier runs cannot prove this one finished.
    a.log_baseline = log_baseline(a.im_log_dir)
    im = IM(a.port)
    im.connect()
    dismiss_reboot_warning(a.port)
    h = im.wait_heading(r"Welcome|Serial Number|Summary", 180)
    log("page:", h)
    if h.startswith("Welcome"):
        im.radio(0)                      # Install on this computer
        im.button(BTN_NEXT)
        h = im.wait_heading(r"Serial Number|Summary")
    if h.startswith("Serial Number"):
        s = "".join(c for c in open(a.serial_file).read() if c.isalnum()).upper()
        if len(s) != 24:
            sys.exit("serial number file must hold 24 letters/digits")
        parts = json.dumps([s[i:i + 4] for i in range(0, 24, 4)])
        im.eval("(function(p){for(var i=0;i<6;i++){var e=document.getElementById('EDIT'+i);"
                "OnHTML_EDIT(e,i,98); e.value=p[i]; OnHTML_EDIT(e,i,99); OnHTML_EDIT(e,i,97);} return 1})(%s)" % parts)
        del s, parts
        im.button(BTN_NEXT)
        log("serial number entered; checking it with the server")
        h = im.wait_heading(r"Summary|System Check|warning", 300)
    if not h.startswith("Summary"):
        log("unexpected page, text follows:\n" + im.text()[:2000])
        sys.exit(1)

    if "Download only" not in im.text():
        im.link(LINK_DOWNLOAD_OPTIONS)
        im.wait_heading(r"Download Options")
        im.radio(1)                      # Download only
        im.checkbox(CHK_BACKGROUND_DOWNLOADER, False)
        im.button(BTN_BACK_TO_SUMMARY)
        im.wait_heading(r"Summary")
    t = im.text()
    m = re.search(r"Estimated download size: ([^\n]+)", t)
    log("summary:", "download only" if "Download only" in t else "?", "|", m.group(1) if m else "")

    accepted = im.eval("(function(){var c=document.getElementById('checkBox_%d'); return c ? c.checked : false})()" % CHK_LICENSE)
    if not accepted and not a.accept_eula:
        log("over to you: in the Installation Manager window, read the licence agreement, tick "
            "'I accept' and press 'Download Now' (or re-run with --accept-eula)")
        while True:                      # wait until the person starts the download
            time.sleep(3)
            try:
                if not im.heading().startswith("Summary"):
                    break
            except (Exception, SystemExit):
                if im_log_says_done(a):
                    return 0
                log("Installation Manager closed before the download started")
                return 1
        log("download started")
        return watch(im, a)
    if not accepted:
        im.checkbox(CHK_LICENSE, True)
    im.button(BTN_NEXT)                  # "Download Now" (same button id as Next)
    log("download started")
    return watch(im, a)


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


def watch(im, a):
    last = ""
    while True:
        time.sleep(15)
        try:
            t = im.text()
        except (Exception, SystemExit):
            if im_log_says_done(a):
                log("Installation Manager closed after downloading all files")
                return 0
            log("Installation Manager is gone (crashed?) before the download finished")
            return 3
        h = next((line.strip() for line in t.splitlines() if line.strip()), "")
        pct = re.findall(r"(\d+)\s*%", t)
        line = f"{h} {pct[-1] + '%' if pct else ''}".strip()
        if line != last:
            log(line)
            last = line
        if re.search(r"internal error with the download", t):
            # This page can be transient while the download is still finishing.
            if im_log_says_done(a):
                log("all files downloaded (the 'internal error' page is stale)")
                return 0
            continue
        if re.search(r"Download Complete|downloaded successfully|have been downloaded", t, re.I):
            log("finished")
            return 0
        if re.search(r"error|failed", h, re.I):
            log("error page:\n" + t[:2000])
            return 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["download"])
    ap.add_argument("--serial-file", required=True)
    ap.add_argument("--accept-eula", action="store_true")
    ap.add_argument("--port", type=int, default=9222)
    ap.add_argument("--im-log-dir", help="folder searched for current-run sldIMLog_*.txt completion messages")
    a = ap.parse_args()
    sys.exit(do_download(a) or 0)


if __name__ == "__main__":
    main()
