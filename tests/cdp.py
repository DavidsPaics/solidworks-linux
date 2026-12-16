#!/usr/bin/env python3
"""Drive WebView2 pages (SOLIDWORKS Installation Manager, welcome dialog, sign-in) through the
Chrome DevTools Protocol instead of the mouse.

WebView2 opens a DevTools port when the browser arguments contain --remote-debugging-port
(scripts set it through the WebView2 AdditionalBrowserArguments policy; see lib/common.sh,
swl_webview2_args). Wine shares the host network, so the port is reachable from Linux.

  cdp.py [--port 9222] list                     pages with their ids, titles and URLs
  cdp.py [--port 9222] eval  <js> [--page RE]   evaluate JavaScript, print the JSON result
  cdp.py [--port 9222] text  [--page RE]        visible text of the page
  cdp.py [--port 9222] shot  <out.png> [--page RE]
  cdp.py [--port 9222] wait  <js> [--timeout S] [--page RE]   wait until <js> is truthy

--page selects the first page whose title or URL matches the regular expression.
Needs the websocket-client module ($SWL_DATA/venv).
"""
import argparse, base64, http.client, json, math, re, socket, sys, time
from urllib.parse import urlsplit

import websocket

TRANSPORT_ERRORS = (OSError, http.client.HTTPException, websocket.WebSocketException, json.JSONDecodeError)
DEFAULT_TIMEOUT = 60


def remaining(deadline):
    seconds = deadline - time.monotonic()
    if seconds <= 0:
        raise TimeoutError("DevTools request timed out")
    return seconds


def pages(port, *, timeout=5):
    # Connect directly. The installer sends its serial over the resulting DevTools session.
    connection = http.client.HTTPConnection("127.0.0.1", port, timeout=timeout)
    try:
        connection.request("GET", "/json/list")
        with connection.getresponse() as response:
            if response.status != 200:
                raise ConnectionError(f"DevTools discovery returned HTTP {response.status}")
            targets = json.load(response)
    finally:
        connection.close()
    if not isinstance(targets, list):
        raise ConnectionError("invalid DevTools discovery response")
    return [p for p in targets if isinstance(p, dict) and p.get("type") == "page"]


def pick(port, pat, *, timeout=5):
    ps = pages(port, timeout=timeout)
    if pat:
        ps = [p for p in ps if re.search(pat, p.get("title", "") + " " + p.get("url", ""), re.I)]
    if not ps:
        raise ConnectionError("no matching page")
    return ps[0]


class Page:
    def __init__(self, page, *, port, timeout=DEFAULT_TIMEOUT):
        address = page.get("webSocketDebuggerUrl")
        if not isinstance(address, str):
            raise ConnectionError("DevTools page has no WebSocket URL")
        try:
            url = urlsplit(address)
            valid = (url.scheme == "ws" and url.hostname in ("127.0.0.1", "localhost")
                     and url.port == port and url.username is None and not url.fragment
                     and url.path.startswith("/devtools/page/"))
        except ValueError:
            valid = False
        if not valid:
            raise ConnectionError("DevTools page returned a WebSocket URL outside the discovery endpoint")
        address = url._replace(netloc=f"127.0.0.1:{port}").geturl()
        sock = socket.create_connection(("127.0.0.1", port), timeout=timeout)
        try:
            self.ws = websocket.create_connection(address, timeout=timeout, suppress_origin=True,
                                                  socket=sock, redirect_limit=0)
        except BaseException:
            sock.close()
            raise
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
    if not 1 <= a.port <= 65535:
        ap.error("--port must be between 1 and 65535")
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
    with Page(target, port=a.port, timeout=remaining(deadline)) as pg:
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
