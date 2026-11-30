# SPDX-License-Identifier: GPL-2.0-or-later
"""Real libcurl transport, exclusively through a local TLS fixture."""
import http.server
import json
import os
from pathlib import Path
import ssl
import subprocess
import sys
import tempfile
import threading

binary, shim = map(lambda p: str(Path(p).resolve()), sys.argv[1:])
with tempfile.TemporaryDirectory(prefix="mp3-lyrics-tls-") as directory:
    work = Path(directory)
    cert, key = work / "cert.pem", work / "key.pem"
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
                    "-subj", "/CN=lrclib.net", "-addext", "subjectAltName=DNS:lrclib.net",
                    "-keyout", str(key), "-out", str(cert)], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for case in ("disabled", "found", "missing", "429", "503", "invalid", "wrong-type", "redirect", "cancel"):
        requests, errors = [], []
        release = threading.Event()

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                requests.append(self.path)
                if (self.headers.get("Host") != "lrclib.net" or
                    self.path != "/api/get?track_name=Fixture&artist_name=Artist&album_name=Album&duration=120" or
                    not self.headers.get("User-Agent", "").startswith("VDR-MP3/")):
                    errors.append(self.path)
                    self.send_error(400)
                    return
                if case == "cancel":
                    release.wait(12)
                    return
                code = {"missing": 404, "429": 429, "503": 503, "redirect": 302}.get(case, 200)
                body = {"id": 7, "trackName": "Fixture", "artistName": "Artist",
                        "albumName": "Album", "duration": 120, "instrumental": False,
                        "syncedLyrics": "[00:01]One\n[00:02.30]Two", "plainLyrics": None}
                if case == "missing":
                    body = {"name": "TrackNotFound", "statusCode": 404}
                raw = b"invalid JSON" if case == "invalid" else json.dumps(body).encode()
                try:
                    self.send_response(code)
                    self.send_header("Content-Type", "text/html" if case == "wrong-type" else "application/json")
                    if code in (429, 503):
                        self.send_header("Retry-After", "5")
                    if code == 302:
                        self.send_header("Location", "https://example.invalid/")
                    self.send_header("Content-Length", str(len(raw)))
                    self.end_headers()
                    self.wfile.write(raw)
                except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
                    pass

            def log_message(self, *_):
                pass

        server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(cert, key)
        server.socket = ctx.wrap_socket(server.socket, server_side=True)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        env = {**os.environ, "LD_PRELOAD": shim, "MP3_TEST_NO_ONLINE_HTTP": "1",
               "MP3_TEST_LRCLIB_HTTP": "1", "MP3_TEST_BRAINZ_CA": str(cert),
               "MP3_TEST_BRAINZ_PORT": str(server.server_port)}
        try:
            subprocess.run([binary, case], check=True, env=env, timeout=15)
            assert len(requests) == (0 if case == "disabled" else 1) and not errors, (case, requests, errors)
        finally:
            release.set()
            server.shutdown()
            server.server_close()
            thread.join()
print("MUSIC_LRCLIB_TLS_FIXTURE=PASS", flush=True)
