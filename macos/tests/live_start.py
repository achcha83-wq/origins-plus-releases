"""Exercise the real guide, local relay and Mac decoder with a single-session test feed."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit


class Feed(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        url = urlsplit(self.path)
        if url.path == "/player_api.php":
            action = parse_qs(url.query).get("action", ["login"])[0]
            response = {
                "login": {"user_info": {"auth": 1, "status": "Active", "allowed_output_formats": ["ts"]}},
                "get_live_categories": [{"category_id": "1", "category_name": "UK | Test"}],
                "get_live_streams": [{"stream_id": 101, "num": 1, "name": "UK | Test HD",
                                      "stream_type": "live", "category_id": "1"}],
                "get_short_epg": {"epg_listings": []},
            }.get(action, {})
            body = json.dumps(response).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if not url.path.endswith("/101.ts"):
            self.send_error(404)
            return

        server = self.server
        with server.lock:
            server.opens.append(time.monotonic())
            count = len(server.opens)
        # Refuse duplicate connections, or simulate a temporarily busy provider.
        if count != server.success_on:
            self.send_error(503)
            return
        self.send_response(200)
        self.send_header("Content-Type", "video/mp2t")
        self.end_headers()
        time.sleep(1.5)
        try:
            for offset in range(0, len(server.ts), 18800):
                self.wfile.write(server.ts[offset:offset + 18800])
                time.sleep(0.035)
        except OSError:
            pass  # The viewer left the channel.


def exercise(executable, server, name, selection, success_on):
    server.success_on = success_on
    server.opens = []
    with tempfile.TemporaryDirectory() as home:
        data = Path(home, "Library/Application Support/Origins+")
        data.mkdir(parents=True, mode=0o700)
        account = dict(server=f"http://127.0.0.1:{server.server_port}", username="fixture",
                       password="local-only", name="Test", uk_gr_only=False)
        (data / "xtream.json").write_text(json.dumps(account))
        env = dict(os.environ, HOME=home, SB_MAC_MUTE="1", SB_ALARM="60",
                   SB_SCRIPT="80:click 970 1005," + selection, SB_SHOT=str(Path(home, "end.png")),
                   SB_SHOT_FRAME="530", SB_SHOT_EXIT="1")
        result = subprocess.run([executable], cwd="/", env=env, capture_output=True, timeout=70, check=True)
        log = result.stderr
    expected = success_on or 2
    assert len(server.opens) == expected, (name, len(server.opens))
    assert log.count(b"IPTV startup interrupted") == int(expected == 2), name
    if expected == 2:
        assert server.opens[1] - server.opens[0] >= 1.45, name
    if name == "preview":
        assert b"handed to the player" in log, name
    assert (b"mac: first picture" in log) == bool(success_on), name
    assert (b"Channel temporarily unavailable" in log) == (success_on is None), name
    print(name, "passed", flush=True)


if __name__ == "__main__":
    app = Path(sys.argv[1]).resolve() / "Contents/MacOS/Origins+"
    with ThreadingHTTPServer(("127.0.0.1", 0), Feed) as server:
        server.lock = threading.Lock()
        server.ts = subprocess.check_output([
            "ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=25",
            "-t", "24", "-an", "-c:v", "libx264", "-preset", "ultrafast", "-g", "50",
            "-pix_fmt", "yuv420p", "-f", "mpegts", "pipe:1"])
        threading.Thread(target=server.serve_forever, daemon=True).start()
        exercise(app, server, "preview", "128:ok", 1)
        exercise(app, server, "before preview", "94:ok", 1)
        exercise(app, server, "busy", "94:ok", 2)
        exercise(app, server, "offline", "94:ok", None)
        server.shutdown()
