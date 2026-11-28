"""Native VDR 2.8.4 integration smoke test, isolated temporary directories."""
import os
from pathlib import Path
import shutil
import socket
import sqlite3
import subprocess
import sys
import time

vdr, plugins, work = map(Path, sys.argv[1:])
for name in ("config/plugins", "cache", "resource", "video", "audio"):
    (work / name).mkdir(parents=True, exist_ok=True)
config = work / "config"
audio = work / "audio"
db = work / "music.db"
for name in ("sources.conf", "channels.conf"):
    shutil.copyfile(vdr / name, config / name)
(config / "plugins/mp3sources.conf").write_text(f"{audio};CI music;0\n")
(config / "svdrphosts.conf").write_text("127.0.0.1\n")
(config / "setup.conf").write_text(
    "PrimaryDVB = 1\nmp3.BgrScan = 0\nmp3.BackgrMode = 0\n"
    "mp3.AudioOutMode = 0\nmp3.AbortAtEOL = 1\nmp3.EnqueueSongs = 0\n"
    "mp3.InitLoopMode = 0\nmp3.InitShuffleMode = 0\n"
)
formats = {"mp3": "libmp3lame", "flac": "flac", "ogg": "libvorbis",
           "opus": "libopus", "wav": "pcm_s16le"}
for ext, codec in formats.items():
    subprocess.run(
        ["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error",
         "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000",
         "-t", "2.2", "-ac", "2", "-c:a", codec,
         "-metadata", f"title=Native {ext}", "-metadata", "artist=CI artist",
         str(audio / f"fixture.{ext}")], check=True)
with socket.socket() as probe:
    probe.bind(("127.0.0.1", 0))
    port = probe.getsockname()[1]
cmd = [str(vdr / "vdr"), "-D-", "--no-kbd", "-c", str(config),
       "-v", str(work / "video"), "--cachedir=" + str(work / "cache"),
       "--resdir=" + str(work / "resource"), "-E-", "-L", str(plugins),
       "-p", str(port), "-P", "mp3testoutput", "-P",
       f"mp3 --library-db={db} --cache={work / 'cache'}"]
log_path = work / "vdr.log"
with log_path.open("w") as log:
    process = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=log,
                               stderr=subprocess.STDOUT,
                               env={**os.environ, "LC_ALL": "C.UTF-8"})
    def wait_for(description, fn, seconds=25):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if process.poll() is not None:
                raise AssertionError(f"VDR exited early: {process.returncode}")
            result = fn()
            if result:
                return result
            time.sleep(0.1)  # bounded test observation, not production polling
        raise AssertionError(f"timed out: {description}")

    def command(line):
        with socket.create_connection(("127.0.0.1", port), timeout=3) as sock:
            sock.settimeout(5)
            with sock.makefile("rwb") as stream:
                def reply():
                    parts = []
                    while True:
                        raw = stream.readline()
                        if not raw:
                            raise AssertionError("unexpected SVDRP disconnect")
                        text = raw.decode("utf-8", errors="replace").rstrip("\r\n")
                        parts.append(text)
                        if len(text) >= 4 and text[3] == " ":
                            return int(text[:3]), "\n".join(parts)
                assert reply()[0] == 220
                stream.write((line + "\r\n").encode())
                stream.flush()
                return reply()

    def ready():
        try:
            return command("PLUG mp3 LIBSTATUS")[0] == 900
        except (OSError, AssertionError):
            return False

    def successful(line):
        code, result = command(line)
        assert code == 900, (line, code, result)
        return result

    def scan(full=False):
        print(successful("PLUG mp3 LIBSCAN" + (" FULL" if full else "")), flush=True)
        def completed():
            result = successful("PLUG mp3 LIBSTATUS")
            if "failed:" in result or "cancelled:" in result:
                raise AssertionError(result)
            return result if "complete:" in result else None
        return wait_for("catalog scan", completed)

    def bytes_received():
        code, value = command("PLUG mp3testoutput BYTES")
        assert code == 900, value
        return tuple(map(int, value.split(" ", 1)[1].split()))

    try:
        wait_for("SVDRP startup", ready, 40)
        first = scan()
        print(first, flush=True)
        assert f"{len(formats)} indexed" in first, first
        with sqlite3.connect(db) as connection:
            rows = connection.execute(
                "SELECT path,title,duration_ms FROM tracks ORDER BY path"
            ).fetchall()
        assert len(rows) == len(formats), rows
        assert {Path(row[0]).suffix[1:] for row in rows} == set(formats), rows
        assert all(row[2] >= 1000 for row in rows), rows
        print("native catalog rows:", rows, flush=True)
        second = scan()
        print(second, flush=True)
        assert f"{len(formats)} unchanged" in second and "0 indexed" in second, second
        for ext in formats:
            before = bytes_received()
            print(successful(f"PLUG mp3 PLAY {audio / ('fixture.' + ext)}"), flush=True)
            def decoded():
                after = bytes_received()
                return after if after[0] - before[0] > 50000 and after[1] - before[1] > 1000 else None
            after = wait_for(f"{ext} decoded PCM", decoded)
            wait_for(f"{ext} end of replay", lambda: command("PLUG mp3 CURR")[0] == 550)
            print(f"native playback {ext}: {after[0]-before[0]} PCM bytes, "
                  f"{after[1]-before[1]} nonzero bytes", flush=True)
    finally:
        if process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=20)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
                raise AssertionError("native VDR shutdown timed out")
        print(log_path.read_text(errors="replace")[-20000:], flush=True)
    assert process.returncode == 0, process.returncode
print("native VDR catalog and playback smoke test passed", flush=True)
