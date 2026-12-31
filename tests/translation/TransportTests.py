"""Exercise native WinHTTP against a local HTTP server without credentials."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import subprocess
import sys
import threading
import time


class Handler(BaseHTTPRequestHandler):
    def do_POST(self):
        self.rfile.read(int(self.headers["Content-Length"]))
        if self.path == "/slow":
            time.sleep(15)
            return
        self.server.quota += 1
        self.send_response(429)
        self.send_header("Retry-After", "3")
        self.end_headers()


with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
    server.quota = 0
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        subprocess.run([sys.argv[1], str(server.server_port)], check=True, timeout=12)
        assert server.quota == 1
    finally:
        server.shutdown()
