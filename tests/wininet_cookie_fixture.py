"""Local HTTP, HTTPS and CONNECT fixtures for synthetic WinINet cookies."""

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import socketserver
import ssl
import sys
import threading


def cookie_flags(headers):
    names = {part.split("=", 1)[0].strip()
             for value in headers.get_all("Cookie", []) for part in value.split(";")}
    return " ".join(f"{name}={int(name in names)}" for name in ("ordinary", "protected", "manual"))


class Origin(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        flags = cookie_flags(self.headers)
        if self.path == "/session/redirect" and flags == "ordinary=1 protected=1 manual=0":
            body = b""
            self.send_response(302)
            self.send_header("Location", f"http://127.0.0.1:{self.server.plain_port}/outside")
        else:
            body = flags.encode("ascii")
            self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, _format, *args):
        pass


class Connect(socketserver.BaseRequestHandler):
    def handle(self):
        self.request.settimeout(8)
        with self.request.makefile("rb", buffering=0) as stream:
            method = stream.readline(4096)
            carries_cookie = False
            for _ in range(32):
                line = stream.readline(4096)
                if line in (b"\r\n", b"\n", b""):
                    break
                carries_cookie |= line.lower().startswith(b"cookie:")
            else:
                return
        if not method.startswith(b"CONNECT 127.0.0.2:443 HTTP/") or carries_cookie:
            self.request.sendall(b"HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
            return
        self.request.sendall(b"HTTP/1.1 200 Connection Established\r\n\r\n")
        with self.server.tls_context.wrap_socket(self.request, server_side=True) as tunnel:
            Origin(tunnel, self.client_address, self.server)


def main():
    work = Path(sys.argv[1])
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(work / "server.pem", work / "server.key")

    plain = ThreadingHTTPServer(("127.0.0.1", 0), Origin)
    secure = ThreadingHTTPServer(("127.0.0.1", 0), Origin)
    secure.plain_port = plain.server_port
    secure.socket = context.wrap_socket(secure.socket, server_side=True)
    proxy = socketserver.ThreadingTCPServer(("127.0.0.1", 0), Connect)
    proxy.tls_context = context
    for server in (plain, secure, proxy):
        threading.Thread(target=server.serve_forever, daemon=True).start()
    (work / "ports").write_text(f"{plain.server_port} {secure.server_port} {proxy.server_address[1]}\n")
    threading.Event().wait()


if __name__ == "__main__":
    main()
