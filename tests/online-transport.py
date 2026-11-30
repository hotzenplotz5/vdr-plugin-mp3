# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise actual libcurl failure paths with a loopback-only TLS peer."""
import argparse
import base64
import http.server
import os
from pathlib import Path
import ssl
import subprocess
import tempfile
import threading

parser = argparse.ArgumentParser()
parser.add_argument("binary", type=Path)
parser.add_argument("shim", type=Path)
args = parser.parse_args()
MBID = "76df3287-6cda-33eb-8e9a-044b5e15ffdd"
PNG = base64.b64decode("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+jF9sAAAAASUVORK5CYII=")


def run_case(work, scenario, provider, cache):
    requests, errors = [], []
    release = threading.Event()

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            requests.append((self.headers.get("Host"), self.path))
            expected_host = "musicbrainz.org" if provider == "brainz" else "coverartarchive.org"
            expected_path = (f"/ws/2/release/{MBID}?fmt=json&inc=recordings%2Bartist-credits%2Brelease-groups%2Blabels"
                             if provider == "brainz" else f"/release/{MBID}/front-500")
            if self.headers.get("Host") != expected_host or self.path != expected_path:
                errors.append(requests[-1])
                self.send_error(400)
                return
            if scenario in ("timeout", "cancel"):
                release.wait(20)
                return
            code = int(scenario) if scenario.isdigit() else (404 if scenario == "negative-write" else 200)
            body = PNG if scenario == "cache-write" else b"not a valid provider body"
            try:
                self.send_response(code)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
                pass

        def log_message(self, *_args):
            pass

    server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(work / "cert.pem", work / "key.pem")
    server.socket = context.wrap_socket(server.socket, server_side=True)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    env = {**os.environ, "LD_PRELOAD": str(args.shim.resolve()),
           "MP3_TEST_NO_ONLINE_HTTP": "1", "MP3_TEST_CAA_HTTP": "1",
           "MP3_TEST_BRAINZ_CA": str(work / "cert.pem"),
           "MP3_TEST_BRAINZ_PORT": str(server.server_port)}
    try:
        subprocess.run([str(args.binary.resolve()), scenario, provider, str(cache)],
                       env=env, check=True, timeout=25)
        expected = 0 if scenario.endswith("-read") else 1
        assert len(requests) == expected and not errors, (scenario, provider, requests, errors)
    finally:
        release.set()
        server.shutdown()
        server.server_close()
        thread.join()


with tempfile.TemporaryDirectory(prefix="mp3-online-tls-") as tmp:
    work = Path(tmp)
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
                    "-subj", "/CN=musicbrainz.org",
                    "-addext", "subjectAltName=DNS:musicbrainz.org,DNS:coverartarchive.org",
                    "-keyout", str(work / "key.pem"), "-out", str(work / "cert.pem")],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for provider in ("brainz", "cover"):
        for scenario in ("404", "429", "503", "invalid", "timeout", "cancel"):
            run_case(work, scenario, provider, work / "unused.db")
    for kind in ("cache", "negative"):
        for action in ("write", "read"):
            run_case(work, f"{kind}-{action}", "cover", work / f"{kind}.db")
print("MUSIC_ONLINE_TLS_FAILURES=PASS", flush=True)
print("MUSIC_ONLINE_TLS_CACHE_RESTART=PASS", flush=True)
