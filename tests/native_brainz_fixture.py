# SPDX-License-Identifier: GPL-2.0-or-later
"""Local TLS-only MusicBrainz fixture for the native VDR integration test."""
import http.server
import json
import ssl
import subprocess
import threading
import time
from urllib.parse import parse_qs, urlsplit

ORIGINAL = "76df3287-6cda-33eb-8e9a-044b5e15ffdd"
ALTERNATIVE = "99b09d02-9cc9-3fed-8431-f162165a9371"


class BrainzFixture:
    def __init__(self, work):
        cert, key = work / "brainz-test-cert.pem", work / "brainz-test-key.pem"
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048",
                        "-nodes", "-days", "1", "-subj", "/CN=musicbrainz.org",
                        "-addext", "subjectAltName=DNS:musicbrainz.org",
                        "-keyout", str(key), "-out", str(cert)],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.requests = []
        self.errors = []
        self.hold = threading.Event()
        self.entered = threading.Event()
        self.release = threading.Event()
        self.finished = threading.Event()
        self.last_request = 0.0
        fixture = self

        def release(mbid):
            original = mbid == ORIGINAL
            credit = [{"name": "CI"}]
            return {"id": mbid, "title": "Continuous", "artist-credit": credit,
                    "date": "2000" if original else "2001",
                    "country": "DE" if original else "GB",
                    "label-info": [{"label": {"name": "Original" if original else "Reissue"}}],
                    "track-count": 2, "medium-count": 1,
                    "media": [{"position": 1, "track-count": 2, "tracks": [
                        {"position": n, "title": f"Part {n}", "artist-credit": credit,
                         "length": 2000} for n in (1, 2)]}]}

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                fixture.last_request = time.monotonic()
                parsed = urlsplit(self.path)
                params = parse_qs(parsed.query)
                base = "/ws/2/release/"
                if (parsed.path == base and params == {
                        "fmt": ["json"], "limit": ["20"],
                        "query": ['release:"Continuous" AND artist:"CI"']}):
                    fixture.requests.append("search")
                    data = {"count": 2, "offset": 0,
                            "releases": [release(ORIGINAL), release(ALTERNATIVE)]}
                elif (parsed.path in (base + ORIGINAL, base + ALTERNATIVE) and
                      params == {"fmt": ["json"],
                                 "inc": ["recordings+artist-credits+release-groups+labels"]}):
                    mbid = parsed.path[len(base):]
                    fixture.requests.append(mbid)
                    data = release(mbid)
                else:
                    fixture.errors.append(self.path)
                    self.send_error(400)
                    return
                held = fixture.hold.is_set()
                if held:
                    fixture.entered.set()
                    if not fixture.release.wait(12):
                        fixture.errors.append("fixture hold timed out")
                    fixture.hold.clear()
                body = json.dumps(data).encode("utf-8")
                try:
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.send_header("Content-Length", str(len(body)))
                    self.end_headers()
                    self.wfile.write(body)
                except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
                    # libcurl may have cooperatively cancelled this request.
                    pass
                finally:
                    if held:
                        fixture.finished.set()

            def log_message(self, *_args):
                pass

        self.server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert, key)
        self.server.socket = context.wrap_socket(self.server.socket, server_side=True)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.env = {"MP3_TEST_BRAINZ_CA": str(cert.resolve()),
                    "MP3_TEST_BRAINZ_PORT": str(self.server.server_port)}

    def arm_hold(self):
        # Test-only pacing: separate intentional operations by more than the
        # production one-second rate slot. Never retry a provider request.
        remaining = 1.2 - (time.monotonic() - self.last_request)
        if remaining > 0:
            time.sleep(remaining)
        assert not self.hold.is_set(), "previous held request not released"
        self.entered.clear()
        self.finished.clear()
        self.release.clear()
        self.hold.set()

    def close(self):
        self.release.set()
        self.server.shutdown()
        self.server.server_close()
        self.thread.join()
