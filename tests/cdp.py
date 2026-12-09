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
import argparse, base64, json, re, sys, time, urllib.request

import websocket


def pages(port):
    with urllib.request.urlopen(f"http://127.0.0.1:{port}/json/list", timeout=5) as r:
        return [p for p in json.load(r) if p.get("type") == "page"]


def pick(port, pat):
    ps = pages(port)
    if pat:
        ps = [p for p in ps if re.search(pat, p.get("title", "") + " " + p.get("url", ""), re.I)]
    if not ps:
        sys.exit("no matching page")
    return ps[0]


class Page:
    def __init__(self, page):
        self.ws = websocket.create_connection(page["webSocketDebuggerUrl"], timeout=60,
                                              suppress_origin=True)
        self.n = 0

    def call(self, method, **params):
        self.n += 1
        self.ws.send(json.dumps({"id": self.n, "method": method, "params": params}))
        while True:
            m = json.loads(self.ws.recv())
            if m.get("id") == self.n:
                if "error" in m:
                    raise RuntimeError(m["error"])
                return m["result"]

    def eval(self, js):
        r = self.call("Runtime.evaluate", expression=js, returnByValue=True, awaitPromise=True)
        if "exceptionDetails" in r:
            raise RuntimeError(r["exceptionDetails"].get("exception", {}).get("description", r["exceptionDetails"]))
        return r["result"].get("value")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=9222)
    ap.add_argument("--page")
    ap.add_argument("--timeout", type=float, default=60)
    ap.add_argument("cmd")
    ap.add_argument("arg", nargs="?")
    a = ap.parse_args()
    if a.cmd == "list":
        for p in pages(a.port):
            print(p["id"], "|", p.get("title", ""), "|", p.get("url", ""))
        return
    pg = Page(pick(a.port, a.page))
    if a.cmd == "eval":
        print(json.dumps(pg.eval(a.arg), indent=1))
    elif a.cmd == "text":
        print(pg.eval("document.body ? document.body.innerText : ''"))
    elif a.cmd == "shot":
        data = pg.call("Page.captureScreenshot", format="png")["data"]
        open(a.arg, "wb").write(base64.b64decode(data))
    elif a.cmd == "wait":
        end = time.time() + a.timeout
        while time.time() < end:
            try:
                if pg.eval(a.arg):
                    return
            except RuntimeError:
                pass
            time.sleep(0.5)
        sys.exit("timeout")
    else:
        sys.exit(f"unknown command {a.cmd}")


if __name__ == "__main__":
    main()
