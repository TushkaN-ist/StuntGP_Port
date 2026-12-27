"""Serve a Stunt GP Vita Web build and route browser races through the SGPN relay."""
import argparse
import base64
from collections import deque
import hashlib
import http.client
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import ipaddress
import os
from pathlib import Path
import re
import select
import socket
import struct
import sys
import threading
import time
from urllib.parse import unquote
import webbrowser

HERE = Path(__file__).resolve().parent
if not (HERE / "relay.py").is_file():
    sys.path.insert(0, str(HERE.parent / "SGP_PSP"))
from relay import Relay, MAX_PACKET, MAX_PLAYERS, MAX_ROOMS

TYPES = {
    ".html": "text/html; charset=utf-8", ".css": "text/css", ".js": "text/javascript",
    ".wasm": "application/wasm", ".data": "application/octet-stream", ".json": "application/json",
    ".png": "image/png", ".jpg": "image/jpeg", ".ico": "image/x-icon", ".svg": "image/svg+xml",
    ".wav": "audio/wav", ".ogg": "audio/ogg", ".mp3": "audio/mpeg", ".woff2": "font/woff2",
}


class Hub:
    """Keep the original single-threaded relay. Never write to TCP under its lock."""
    def __init__(self, udp):
        self.udp = udp
        self.clients = {}
        self.serial = 0
        self.lock = threading.Lock()
        self.relay = Relay(self.send)

    def join(self, ip):
        with self.lock:
            if len(self.clients) >= MAX_PLAYERS * MAX_ROOMS:
                return None
            # Negative pseudo-ports cannot collide with handheld UDP endpoints.
            self.serial -= 1
            address = (ip, self.serial)
            self.clients[address] = deque(maxlen=128)
            return address

    def leave(self, address):
        with self.lock:
            del self.clients[address]

    def send(self, data, address):
        if address[1] >= 0:
            self.udp.sendto(data, address)
        elif address in self.clients:
            self.clients[address].append(data)
        else:
            raise ConnectionError

    def receive(self, data, address):
        with self.lock:
            now = time.monotonic()
            self.relay.pump(now)
            self.relay.receive(data, address, now)
            self.relay.pump(now)

    def receive_udp(self):
        while True:
            try:
                data, address = self.udp.recvfrom(65535)
                self.receive(data, address)
            except (ConnectionResetError, ConnectionRefusedError, TimeoutError):
                continue
            except OSError:
                return  # socket closed on shutdown


def frame(payload, opcode=2):
    length = len(payload)
    if length <= 125:
        return bytes([128 | opcode, length]) + payload
    return struct.pack("!BBH", 128 | opcode, 126, length) + payload


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    # No read-ahead. The WebSocket pump waits on the actual TCP socket.
    rbufsize = 0
    timeout = 15
    disable_nagle_algorithm = True

    def handle(self):
        try:
            super().handle()
        except (ConnectionError, TimeoutError):
            pass

    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cross-Origin-Resource-Policy", "same-origin")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()

    def do_HEAD(self):
        self.do_GET()

    def do_GET(self):
        # Restrict both Host and Origin so an unrelated web page cannot use
        # this endpoint even when the server is listening on localhost.
        ip, port = self.connection.getsockname()
        hosts = {ip}
        if ipaddress.ip_address(ip).is_loopback:
            hosts.add("localhost")
        host = self.headers.get("Host", "").lower()
        if host not in {f"{h}:{port}" for h in hosts} and not (port == 80 and host in hosts):
            return self.send_error(403)
        path = unquote(self.path.partition("?")[0])
        if path == "/relay" and self.command == "GET":
            if self.headers.get_all("Origin") != ["http://" + host]:
                return self.send_error(403)
            return self.upgrade()
        if path == "/":
            path = "/index.html"
        parts = path.split("/")
        if parts[0] or "\\" in path or ":" in path or "\0" in path or any(
                not name or name.startswith(".") or name.endswith((".", " ")) for name in parts[1:]):
            return self.send_error(404)
        site = self.server.site
        try:
            file = site.joinpath(*parts[1:]).resolve(strict=True)
            mime = TYPES.get(file.suffix.lower())
            if not mime or not file.is_relative_to(site) or not file.is_file():
                return self.send_error(404)
            content = file.open("rb")
        except (OSError, ValueError, RuntimeError):
            return self.send_error(404)
        with content:
            size = os.fstat(content.fileno()).st_size
            start, end = 0, size - 1
            # HTMLAudioElement probes WAV headers and seeks when looping.
            span = re.fullmatch(r"bytes=([0-9]{0,20})-([0-9]{0,20})", self.headers.get("Range", ""))
            if span and any(span.groups()):
                left, right = span.groups()
                if left:
                    start = int(left)
                    if right:
                        end = min(end, int(right))
                else:
                    start = max(0, size - int(right))
                if start > end:
                    self.send_response(416)
                    self.send_header("Content-Range", f"bytes */{size}")
                    self.send_header("Content-Length", "0")
                    return self.end_headers()
                self.send_response(206)
                self.send_header("Content-Range", f"bytes {start}-{end}/{size}")
            else:
                self.send_response(200)
            length = end - start + 1
            self.send_header("Content-Type", mime)
            self.send_header("Content-Length", str(length))
            self.send_header("Accept-Ranges", "bytes")
            self.end_headers()
            if self.command == "GET" and length:
                self.connection.sendfile(content, start, length)

    def upgrade(self):
        key = self.headers.get("Sec-WebSocket-Key", "")
        try:
            valid = len(base64.b64decode(key, validate=True)) == 16
        except ValueError:
            valid = False
        if (not valid or self.headers.get("Upgrade", "").lower() != "websocket" or
                "upgrade" not in self.headers.get("Connection", "").lower() or
                self.headers.get("Sec-WebSocket-Version") != "13"):
            return self.send_error(400)
        hub = self.server.hub
        address = hub.join(self.client_address[0])
        if address is None:
            return self.send_error(503)
        self.close_connection = True
        try:
            token = hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()
            self.send_response(101)
            self.send_header("Upgrade", "websocket")
            self.send_header("Connection", "Upgrade")
            self.send_header("Sec-WebSocket-Accept", base64.b64encode(token).decode())
            self.end_headers()
            self.exchange(hub, address)
        finally:
            hub.leave(address)

    def read_exact(self, size):
        data = bytearray()
        while len(data) < size:
            block = self.rfile.read(size - len(data))
            if not block:
                raise ConnectionError
            data.extend(block)
        return data

    def exchange(self, hub, address):
        outgoing = hub.clients[address]
        partial = None
        while True:
            while outgoing:
                self.wfile.write(frame(outgoing.popleft()))
            if not select.select([self.connection], [], [], 0.005)[0]:
                continue
            first, second = self.read_exact(2)
            op, length = first & 15, second & 127
            final = first & 128
            if first & 112 or not second & 128 or length == 127:
                break
            if op >= 8 and (not final or length > 125):
                break
            if length == 126:
                length, = struct.unpack("!H", self.read_exact(2))
                if length < 126:
                    break
            if length > MAX_PACKET:
                break
            mask = self.read_exact(4)
            payload = bytes(v ^ mask[i % 4] for i, v in enumerate(self.read_exact(length)))
            if op == 8:
                return self.wfile.write(frame(b"", 8))
            if op == 9:
                self.wfile.write(frame(payload, 10))
                continue
            if op == 10:
                continue
            if op == 2 and partial is None:
                partial = payload
            elif op == 0 and partial is not None and len(partial) + length <= MAX_PACKET:
                partial += payload
            else:
                break
            if final:
                hub.receive(partial, address)
                partial = None
        self.wfile.write(frame(struct.pack("!H", 1002), 8))


def already_running(port, index):
    """Make a second click on Play.cmd reopen this running local build."""
    client = http.client.HTTPConnection("127.0.0.1", port, timeout=1)
    try:
        client.request("GET", "/")
        response = client.getresponse()
        return response.status == 200 and response.read(len(index)+1) == index
    except (OSError, http.client.HTTPException):
        return False
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bind", type=ipaddress.IPv4Address, default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8768, help="HTTP and WebSocket port")
    parser.add_argument("--udp-port", type=int, help="Also accept PSP/Vita Relay clients on this UDP port")
    parser.add_argument("--open", action="store_true", help="Open the game in your default browser")
    args = parser.parse_args()
    if not 1 <= args.port <= 65535 or (args.udp_port is not None and not 1024 <= args.udp_port <= 55535):
        parser.error("Use HTTP port 1..65535 and UDP port 1024..55535")
    site = HERE / "site" if (HERE / "site").is_dir() else HERE / "out" / "site"
    if not (site / "index.html").is_file():
        parser.error(f"Build missing at {site}")
    bind = str(args.bind)
    url = f"http://{'127.0.0.1' if args.bind.is_unspecified else bind}:{args.port}/"
    udp = None
    try:
        with ThreadingHTTPServer((bind, args.port), Handler) as server:
            server.site = site.resolve()
            if args.udp_port:
                udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                udp.bind((bind, args.udp_port))
                udp.settimeout(0.25)
            server.hub = Hub(udp)
            if udp:
                threading.Thread(target=server.hub.receive_udp, daemon=True).start()
                print(f"Handheld relay on UDP {bind}:{args.udp_port}", flush=True)
            print(f"Stunt GP Vita Web {url}  (Ctrl+C to stop)", flush=True)
            if args.open:
                webbrowser.open(url)
            server.serve_forever()
    except KeyboardInterrupt:
        pass
    except OSError as error:
        if (args.open and bind == "127.0.0.1" and not args.udp_port
                and already_running(args.port, (site / "index.html").read_bytes())):
            webbrowser.open(url)
            return
        parser.error(str(error))
    finally:
        if udp:
            udp.close()


if __name__ == "__main__":
    main()

