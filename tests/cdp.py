#!/usr/bin/env python3
"""Drive WebView2 pages (SOLIDWORKS Installation Manager, welcome dialog, sign-in) through the
Chrome DevTools Protocol instead of the mouse.

WebView2 opens a DevTools port when the browser arguments contain --remote-debugging-port
(scripts set it through the WebView2 AdditionalBrowserArguments policy; see lib/common.sh,
swl_webview2_debug). Wine shares the host network, so the port is reachable from Linux.

  cdp.py [--port 9222] list                     pages with their ids, titles and URLs
  cdp.py [--port 9222] eval  <js> [--page RE]   evaluate JavaScript, print the JSON result
  cdp.py [--port 9222] text  [--page RE]        visible text of the page
  cdp.py [--port 9222] shot  <out.png> [--page RE]
  cdp.py [--port 9222] wait  <js> [--timeout S] [--page RE]   wait until <js> is truthy

--page selects the first page whose title or URL matches the regular expression.
Needs the websocket-client module ($SWL_DATA/venv).
"""
import argparse, base64, json, math, re, sys, time, urllib.request

import websocket

TRANSPORT_ERRORS = (OSError, websocket.WebSocketException, json.JSONDecodeError)
DEFAULT_TIMEOUT = 60


def remaining(deadline):
    seconds = deadline - time.monotonic()
    if seconds <= 0:
        raise TimeoutError("DevTools request timed out")
    return seconds


def pages(port, *, timeout=5):
    with urllib.request.urlopen(f"http://127.0.0.1:{port}/json/list", timeout=timeout) as r:
        return [p for p in json.load(r) if p.get("type") == "page"]


def pick(port, pat, *, timeout=5):
    ps = pages(port, timeout=timeout)
    if pat:
        ps = [p for p in ps if re.search(pat, p.get("title", "") + " " + p.get("url", ""), re.I)]
    if not ps:
        raise ConnectionError("no matching page")
    return ps[0]


class Page:
    def __init__(self, page, *, timeout=DEFAULT_TIMEOUT):
        self.ws = websocket.create_connection(page["webSocketDebuggerUrl"], timeout=timeout,
                                              suppress_origin=True)
        self.n = 0

    def close(self):
        self.ws.shutdown()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def call(self, method, *, deadline=None, **params):
        if deadline is None:
            deadline = time.monotonic() + DEFAULT_TIMEOUT
        self.n += 1
        self.ws.settimeout(remaining(deadline))
        self.ws.send(json.dumps({"id": self.n, "method": method, "params": params}))
        while True:
            self.ws.settimeout(remaining(deadline))
            message = self.ws.recv()
            if not message:
                raise ConnectionError("DevTools page closed")
            m = json.loads(message)
            if m.get("id") == self.n:
                if "error" in m:
                    raise RuntimeError(m["error"])
                return m["result"]

    def eval(self, js, *, deadline=None):
        r = self.call("Runtime.evaluate", deadline=deadline, expression=js,
                      returnByValue=True, awaitPromise=True)
        if "exceptionDetails" in r:
            raise RuntimeError(r["exceptionDetails"].get("exception", {}).get("description", r["exceptionDetails"]))
        return r["result"].get("value")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=9222)
    ap.add_argument("--page")
    ap.add_argument("--timeout", type=float, default=DEFAULT_TIMEOUT)
    ap.add_argument("cmd", choices=["list", "eval", "text", "shot", "wait"])
    ap.add_argument("arg", nargs="?")
    a = ap.parse_args()
    if not math.isfinite(a.timeout) or a.timeout <= 0:
        ap.error("--timeout must be a positive number of seconds")
    if a.cmd in ("eval", "shot", "wait") and a.arg is None:
        ap.error(f"{a.cmd} requires an argument")
    deadline = time.monotonic() + a.timeout
    if a.cmd == "list":
        for p in pages(a.port, timeout=min(5, remaining(deadline))):
            print(p["id"], "|", p.get("title", ""), "|", p.get("url", ""))
        return
    target = pick(a.port, a.page, timeout=min(5, remaining(deadline)))
    with Page(target, timeout=remaining(deadline)) as pg:
        if a.cmd == "eval":
            print(json.dumps(pg.eval(a.arg, deadline=deadline), indent=1))
        elif a.cmd == "text":
            print(pg.eval("document.body ? document.body.innerText : ''", deadline=deadline))
        elif a.cmd == "shot":
            data = pg.call("Page.captureScreenshot", deadline=deadline, format="png")["data"]
            with open(a.arg, "wb") as file:
                file.write(base64.b64decode(data))
        elif a.cmd == "wait":
            while True:
                try:
                    if pg.eval(a.arg, deadline=deadline):
                        return
                except RuntimeError:
                    pass
                time.sleep(min(0.5, remaining(deadline)))


if __name__ == "__main__":
    try:
        main()
    except TRANSPORT_ERRORS + (RuntimeError,) as error:
        sys.exit(str(error))
