"""Native VDR 2.8.4 integration smoke test, isolated temporary directories."""
import argparse
import json
import os
from pathlib import Path
import shutil
import socket
import sqlite3
import subprocess
import time

parser = argparse.ArgumentParser()
parser.add_argument("vdr", type=Path)
parser.add_argument("plugins", type=Path)
parser.add_argument("work", type=Path)
parser.add_argument("--reuse-cache", action="store_true")
parser.add_argument("--specialized", action="store_true")
parser.add_argument("--artwork", action="store_true")
parser.add_argument("--cover-mode", type=int, choices=(0, 1, 2), default=2)
parser.add_argument("--gain-mode", type=int, choices=(0, 1, 2), default=0)
args = parser.parse_args()
vdr, plugins, work = args.vdr, args.plugins, args.work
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
    f"PrimaryDVB = 1\nmp3.BgrScan = {2 if args.reuse_cache else 0}\nmp3.BackgrMode = {2 if args.artwork else 0}\n"
    f"mp3.CoverMode = {args.cover_mode}\nmp3.ReplayGainMode = {args.gain_mode}\n"
    + ("mp3.TargetLevel = 0\nmp3.AudioMode = 0\n" if args.gain_mode else "") +
    "mp3.AudioOutMode = 0\nmp3.AbortAtEOL = 1\nmp3.EnqueueSongs = 0\n"
    "mp3.InitLoopMode = 0\nmp3.InitShuffleMode = 0\nmp3.KeepSelect = 0\n"
)
formats = {"mp3": "libmp3lame", "flac": "flac", "ogg": "libvorbis",
           "opus": "libopus", "wav": "pcm_s16le"}
if args.specialized:
    formats = {"mp3": "libmp3lame", "ogg": "libvorbis"}

def cache_entries():
    path = work / "cache/id3info.cache"
    result = {}
    for block in path.read_text(encoding="utf-8").split("##BEGIN\n")[1:]:
        fields = dict(line.split("=", 1) for line in block.splitlines() if "=" in line)
        result[Path(fields["Filename"]).suffix[1:]] = fields
    assert set(result) == set(formats), result
    return result

previous_cache = cache_entries() if args.reuse_cache else None
for number, (ext, codec) in enumerate(formats.items(), 1):
    if args.reuse_cache:
        assert (audio / f"fixture.{ext}").is_file()
        continue
    subprocess.run(
        ["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error",
         "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000",
         "-t", "2.2", "-ac", "2", "-c:a", codec,
         "-metadata", f"title=Native {ext}", "-metadata", "artist=CI artist",
         "-metadata", "album=Native album", "-metadata", "album_artist=CI artist",
         "-metadata", f"track={number}"] +
        (["-metadata", "REPLAYGAIN_TRACK_GAIN=-6.020599913 dB",
          "-metadata", "REPLAYGAIN_TRACK_PEAK=0.5",
          "-metadata", "REPLAYGAIN_ALBUM_GAIN=-12.041199826 dB",
          "-metadata", "REPLAYGAIN_ALBUM_PEAK=0.5"] if args.gain_mode and ext=="flac" else []) +
        [str(audio / f"fixture.{ext}")], check=True)
if args.artwork:
    assert not args.reuse_cache and not args.specialized
    cover = work / "cover.png"
    subprocess.run(["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error",
                    "-f", "lavfi", "-i", "color=c=blue:s=96x64", "-vf",
                    "drawbox=x=0:y=0:w=48:h=64:color=red:t=fill", "-frames:v", "1",
                    "-threads", "1", str(cover)], check=True)
    tagged = work / "tagged.mp3"
    subprocess.run(["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error",
                    "-i", str(audio / "fixture.mp3"), "-i", str(cover), "-map", "0:a", "-map", "1:v",
                    "-c", "copy", "-id3v2_version", "3", "-metadata:s:v", "comment=Cover (front)",
                    str(tagged)], check=True)
    tagged.replace(audio / "fixture.mp3")
    expected = work / "expected.m2v"
    width, height, size, top = ((720, 576, 576, 0), (1280, 720, 540, 60),
                                (1920, 1080, 810, 90))[args.cover_mode]
    if args.cover_mode == 0:
        cover_filter = "scale=720:576:force_original_aspect_ratio=decrease,pad=720:576:(ow-iw)/2:(oh-ih)/2,setsar=1"
    else:
        small = f"{width//4}:{height//4}"
        cover_filter = (
            f"split=2[ambient][album];[ambient]scale={small}:force_original_aspect_ratio=increase:"
            f"force_divisible_by=2,crop={small},boxblur=16:2,eq=brightness=-0.18:saturation=0.7,"
            f"scale={width}:{height}:flags=bicubic,setsar=1[bg];[album]scale={size}:{size}:"
            f"force_original_aspect_ratio=decrease:force_divisible_by=2:flags=lanczos,setsar=1[fg];"
            f"[bg][fg]overlay=(W-w)/2:{top}+({size}-h)/2"
        )
    subprocess.run(["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error",
                    "-threads", "1", "-i", str(cover), "-an", "-filter_threads", "1", "-vf",
                    cover_filter,
                    "-frames:v", "1", "-c:v", "mpeg2video", "-q:v", "2", "-pix_fmt", "yuv420p", "-r", "25",
                    "-threads", "1", "-f", "mpeg2video", str(expected)], check=True)
    streams = json.loads(subprocess.check_output(["ffprobe", "-v", "error", "-select_streams", "v:0",
                    "-show_entries", "stream=width,height", "-of", "json", str(expected)], text=True))["streams"]
    assert len(streams) == 1 and (streams[0]["width"], streams[0]["height"]) == (width, height), streams
    # Independently decode the still and check the uncropped foreground
    # and dimmed colored background, rather than just comparing hashes.
    if args.cover_mode:
        pixels = subprocess.check_output(["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error",
            "-i", str(expected), "-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "rgb24", "-threads", "1", "-"])
        assert len(pixels) == width * height * 3
        def pixel(x, y):
            i = (y * width + x) * 3
            return tuple(pixels[i:i+3])
        left = pixel(width//2-size//4, height//2)
        right = pixel(width//2+size//4, height//2)
        ambient = pixel(width//8, height//2)
        assert left[0] > 200 and left[2] < 50 and right[2] > 200 and right[0] < 50, (left, right)
        assert ambient[0] < left[0]-20 and ambient[0] > 30, ambient
        print(f"decoded {width}x{height} ambient cover layout verified", flush=True)
    expected_hash = 14695981039346656037
    for byte in expected.read_bytes():
        expected_hash = ((expected_hash ^ byte) * 1099511628211) & ((1 << 64) - 1)
# Isolate the optional converter from the rest of the host PATH in the
# artwork run. The Python fixture generator retains its normal environment.
# Removing this test-only link makes ffmpeg genuinely unavailable to VDR.
vdr_env = {**os.environ, "LC_ALL": "C.UTF-8"}
if args.artwork:
    converter_dir = work / "converter-bin"
    converter_dir.mkdir(exist_ok=True)
    converter_link = converter_dir / "ffmpeg"
    actual_ffmpeg = shutil.which("ffmpeg")
    assert actual_ffmpeg
    converter_link.symlink_to(Path(actual_ffmpeg).resolve())
    vdr_env["PATH"] = str(converter_dir.resolve())
    other_cover = work / "other-cover.png"
    subprocess.run(["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error",
                    "-f", "lavfi", "-i", "color=c=green:s=64x96",
                    "-frames:v", "1", "-threads", "1", str(other_cover)], check=True)
    assert other_cover.read_bytes() != cover.read_bytes()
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
                               env=vdr_env)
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

    def energy_received():
        return int(successful("PLUG mp3testoutput ENERGY").split(" ", 1)[1])

    def still_picture():
        code, value = command("PLUG mp3testoutput STILL")
        assert code == 900, value
        return tuple(map(int, value.split(" ", 1)[1].split()))

    def control_counts():
        code, value = command("PLUG mp3testoutput CONTROL")
        assert code == 900, value
        return tuple(map(int, value.split(" ", 1)[1].split()))

    def read_playlists():
        with sqlite3.connect(db) as connection:
            return connection.execute(
                "SELECT playlists.name,tracks.path FROM playlists JOIN playlist_tracks ON playlists.id=playlist_tracks.playlist_id "
                "JOIN tracks ON tracks.id=playlist_tracks.track_id ORDER BY playlists.name,playlist_tracks.position"
            ).fetchall()

    def read_favorites():
        with sqlite3.connect(db) as connection:
            return connection.execute(
                "SELECT tracks.path FROM favorites JOIN tracks ON tracks.id=favorites.track_id ORDER BY tracks.path"
            ).fetchall()

    def osd_contains(title, current=""):
        code, result = command("PLUG mp3testoutput OSD")
        assert code == 900, result
        parts = result.split(" ", 1)[1].split("|", 1)
        return parts[0] == title and (not current or current in parts[1])

    def key(name):
        code, result = command("HITK " + name)
        assert code == 250, result

    def open_library():
        code, result = command("PLUG mp3 MAIN")
        assert code == 250, result
        wait_for("native MP3 root", lambda: osd_contains("MP3", "Music library"))
        key("Ok")
        wait_for("native library home", lambda: osd_contains("Music library", "Artists"))

    try:
        wait_for("SVDRP startup", ready, 40)
        first = scan()
        print(first, flush=True)
        if args.reuse_cache:
            assert "0 indexed" in first and f"{len(formats)} unchanged" in first, first
            first = scan(full=True)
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
        expected_favorites = [("fixture.mp3",)] if args.reuse_cache else []
        assert read_favorites() == expected_favorites
        second_ext = "ogg" if args.specialized else "flac"
        stored_playlist = [("m", "fixture." + second_ext), ("m", "fixture.mp3")]
        assert read_playlists() == (stored_playlist if args.reuse_cache else [])
        second = scan()
        print(second, flush=True)
        assert f"{len(formats)} unchanged" in second and "0 indexed" in second, second
        complete_pcm = {}
        complete_energy = {}
        for ext in formats:
            before = bytes_received()
            energy_before = energy_received()
            print(successful(f"PLUG mp3 PLAY {audio / ('fixture.' + ext)}"), flush=True)
            def decoded():
                after = bytes_received()
                return after if after[0] - before[0] > 50000 and after[1] - before[1] > 1000 else None
            wait_for(f"{ext} decoded PCM", decoded)
            wait_for(f"{ext} end of replay", lambda: command("PLUG mp3 CURR")[0] == 550)
            after = bytes_received()
            complete_pcm[ext] = after[0]-before[0]
            complete_energy[ext] = energy_received()-energy_before
            print(f"native playback {ext}: {after[0]-before[0]} PCM bytes, "
                  f"{after[1]-before[1]} nonzero bytes", flush=True)

        if args.gain_mode:
            assert not args.specialized and not args.reuse_cache
            with sqlite3.connect(db) as connection:
                gains = connection.execute(
                    "SELECT rg_track_gain,rg_track_peak,rg_album_gain,rg_album_peak "
                    "FROM tracks WHERE path='fixture.flac'").fetchone()
            assert gains and abs(gains[0]+6.020599913)<1e-6 and gains[1]==0.5, gains
            assert abs(gains[2]+12.041199826)<1e-6 and gains[3]==0.5, gains
            # Play the same FLAC bytes through the catalog, not SVDRP PLAY.
            # Classic normalization is disabled for the reference only.
            open_library()
            key("Down"); key("Down"); key("Down"); key("Ok")
            wait_for("gain track list", lambda: osd_contains("All tracks", "Native mp3"))
            key("Down")
            wait_for("gain FLAC selected", lambda: osd_contains("All tracks", "Native flac"))
            before=bytes_received()
            energy_before=energy_received()
            key("Blue")
            wait_for("gain FLAC PCM", lambda: bytes_received()[0]-before[0]>50000)
            wait_for("gain FLAC end", lambda: command("PLUG mp3 CURR")[0]==550)
            assert bytes_received()[0]-before[0]==complete_pcm["flac"]
            ratio=(energy_received()-energy_before)/complete_energy["flac"]
            expected=0.25 if args.gain_mode==1 else 0.0625
            assert abs(ratio-expected)<expected*0.02, (ratio,expected)
            print(f"native ReplayGain mode {args.gain_mode} PCM energy ratio {ratio:.6f} passed", flush=True)

        if args.reuse_cache and not args.specialized:
            # Exercise repeated open/start/close with cached decoder identity.
            for ext in ("opus","flac","opus","mp3","opus"):
                before=bytes_received()
                successful(f"PLUG mp3 PLAY {audio / ('fixture.' + ext)}")
                wait_for(f"cached {ext} replay PCM", lambda: bytes_received()[0]-before[0]>50000)
                wait_for(f"cached {ext} replay end", lambda: command("PLUG mp3 CURR")[0]==550)
                assert bytes_received()[0]-before[0]==complete_pcm[ext], ext
            print("native repeated cached Opus/FLAC/MP3 startup and complete PCM passed",flush=True)
            # Slow the test-only sink so key transitions happen during real I/O.
            # The normal background metadata/normalization worker is enabled.
            successful("PLUG mp3testoutput DELAY 20")
            before = bytes_received()
            successful(f"PLUG mp3 PLAY {audio / 'fixture.mp3'}")
            wait_for("active PCM for pause", lambda: bytes_received()[0]-before[0] > 10000)
            play_count, freeze_count = control_counts()
            key("Pause")
            wait_for("device freeze", lambda: control_counts()[1] > freeze_count)
            paused_pcm = bytes_received()
            time.sleep(0.3)
            assert bytes_received() == paused_pcm, "PCM continued during pause"
            key("Play")
            wait_for("device resume", lambda: control_counts()[0] > play_count)
            play_count, freeze_count = control_counts()
            key("Pause")
            wait_for("second device freeze", lambda: control_counts()[1] > freeze_count)
            before = bytes_received()
            successful(f"PLUG mp3 PLAY {audio / 'fixture.flac'}")
            wait_for("replacement resumes paused player", lambda: control_counts()[0] > play_count)
            wait_for("replacement decoded PCM", lambda: bytes_received()[0]-before[0] > 50000)
            wait_for("replacement end", lambda: command("PLUG mp3 CURR")[0] == 550, 40)
            assert bytes_received()[0]-before[0] == complete_pcm["flac"], "old PCM leaked into replacement"
            successful("PLUG mp3testoutput DELAY 0")
            print("native pause/resume and paused queue replacement with background scan enabled passed", flush=True)

        if args.artwork:
            successful("PLUG mp3testoutput DELAY 20")
            open_library()
            key("Down"); key("Down"); key("Down"); key("Ok")
            wait_for("embedded cover track", lambda: osd_contains("All tracks", "Native mp3"))
            count, _, _, _ = still_picture()
            before = bytes_received()
            key("Blue")
            wait_for("embedded cover delivered to VDR device",
                     lambda: still_picture()[0] > count and still_picture()[1:] == (expected_hash, width, height)
                     and successful("PLUG mp3testoutput STILLPES").split()[-1] == "1")
            wait_for("embedded cover track end", lambda: command("PLUG mp3 CURR")[0] == 550)
            assert bytes_received()[0]-before[0] == complete_pcm["mp3"]
            print(f"native embedded cover {width}x{height} still picture and full audio playback passed", flush=True)
            shutil.copyfile(cover, audio / "fixture.flac.png")
            # Track-specific sidecars use the stem, not the audio extension.
            (audio / "fixture.flac.png").rename(audio / "fixture.png")
            open_library()
            key("Down"); key("Down"); key("Down"); key("Ok")
            wait_for("local cover track list", lambda: osd_contains("All tracks", "Native mp3"))
            key("Down")
            wait_for("local cover track", lambda: osd_contains("All tracks", "Native flac"))
            count, _, _, _ = still_picture()
            before = bytes_received()
            key("Blue")
            wait_for("local cover delivered to VDR device",
                     lambda: still_picture()[0] > count and still_picture()[1:] == (expected_hash, width, height)
                     and successful("PLUG mp3testoutput STILLPES").split()[-1] == "1")
            wait_for("local cover track end", lambda: command("PLUG mp3 CURR")[0] == 550)
            assert bytes_received()[0]-before[0] == complete_pcm["flac"]
            (audio / "fixture.png").unlink()
            print(f"native local cover {width}x{height} still picture and full audio playback passed", flush=True)

            # Keep the audio fixture unchanged. The same selected FLAC track
            # now has either no artwork or an undecodable PNG-signature file.
            # The prior HD image must not be reused and audio must finish.
            for broken_cover in (False, True):
                if broken_cover:
                    (audio / "fixture.png").write_bytes(b"\x89PNG\r\n\x1a\n")
                open_library()
                key("Down"); key("Down"); key("Down"); key("Ok")
                wait_for("fallback track list", lambda: osd_contains("All tracks", "Native mp3"))
                key("Down")
                wait_for("fallback track selected", lambda: osd_contains("All tracks", "Native flac"))
                count, _, _, _ = still_picture()
                before = bytes_received()
                key("Blue")
                wait_for("fallback picture delivered", lambda: still_picture()[0] > count)
                wait_for("fallback audio end", lambda: command("PLUG mp3 CURR")[0] == 550)
                assert bytes_received()[0]-before[0] == complete_pcm["flac"]
                assert still_picture()[1] != expected_hash, "stale cover after missing or corrupt artwork"
                if broken_cover:
                    (audio / "fixture.png").unlink()
            print("native missing and corrupt cover fallback with full audio playback passed", flush=True)

            # Different image bytes force a cache miss. With ffmpeg absent,
            # VDR must still send its static fallback and every PCM byte.
            shutil.copyfile(other_cover, audio / "fixture.png")
            converter_link.unlink()
            assert shutil.which("ffmpeg", path=vdr_env["PATH"]) is None
            try:
                open_library()
                key("Down"); key("Down"); key("Down"); key("Ok")
                wait_for("converter-free track list", lambda: osd_contains("All tracks", "Native mp3"))
                key("Down")
                wait_for("converter-free track selected", lambda: osd_contains("All tracks", "Native flac"))
                count, _, _, _ = still_picture()
                before = bytes_received()
                key("Blue")
                wait_for("converter-free fallback", lambda: still_picture()[0] > count)
                wait_for("converter-free audio end", lambda: command("PLUG mp3 CURR")[0] == 550)
                assert bytes_received()[0]-before[0] == complete_pcm["flac"]
                assert still_picture()[1] != expected_hash
                print("native playback without ffmpeg and full audio passed", flush=True)
            finally:
                converter_link.symlink_to(Path(actual_ffmpeg).resolve())
                (audio / "fixture.png").unlink()
            successful("PLUG mp3testoutput DELAY 0")

        # Drive the actual native OSD through VDR's remote-key interface.
        # No test-only playback command is used.
        open_library()
        key("Down"); key("Down"); key("Down")
        wait_for("all tracks selection", lambda: osd_contains("Music library", "All tracks"))
        key("Ok")
        wait_for("native track query", lambda: osd_contains("All tracks", "Native "))
        key("Ok")
        wait_for("native track details", lambda: osd_contains("Track details"))
        before = bytes_received()
        key("Blue")
        wait_for("library track decoded PCM", lambda: bytes_received()[0]-before[0] > 50000)
        wait_for("library track end", lambda: command("PLUG mp3 CURR")[0] == 550)
        print("native library OSD track playback passed", flush=True)

        open_library()
        key("Down")
        wait_for("album selection", lambda: osd_contains("Music library", "Albums"))
        key("Ok")
        wait_for("native album query", lambda: osd_contains("Albums", "Native album"))
        before = bytes_received()
        key("Blue")
        minimum_pcm = int(sum(complete_pcm.values()) * 0.85)
        wait_for("complete album PCM", lambda: bytes_received()[0]-before[0] >= minimum_pcm, 40)
        wait_for("album end", lambda: command("PLUG mp3 CURR")[0] == 550)
        album_pcm = bytes_received()[0]-before[0]
        assert album_pcm == sum(complete_pcm.values()), (album_pcm, complete_pcm)
        print("native library OSD complete album playback passed:", album_pcm, flush=True)

        key("Back")
        wait_for("library home after album", lambda: osd_contains("Music library"))
        key("Down"); key("Down"); key("Down"); key("Down")
        wait_for("search selection", lambda: osd_contains("Music library", "Search music"))
        key("Ok")
        wait_for("native search editor", lambda: osd_contains("Search music", "Search term"))
        key("Right"); key("7"); key("Ok")
        key("Down")
        wait_for("search submit", lambda: osd_contains("Search music", "Start search"))
        key("Ok")
        wait_for("native music search result", lambda: osd_contains("Search results: p", "Native mp3"))
        before = bytes_received()
        key("Blue")
        wait_for("search result playback", lambda: bytes_received()[0]-before[0] > 50000)
        wait_for("search result end", lambda: command("PLUG mp3 CURR")[0] == 550)
        assert bytes_received()[0]-before[0] == complete_pcm["mp3"]
        print("native OSD search and result playback passed", flush=True)

        def open_favorites():
            open_library()
            for _ in range(5):
                key("Down")
            wait_for("favorites selection", lambda: osd_contains("Music library", "Favorites"))
            key("Ok")
            wait_for("favorites view", lambda: osd_contains("Favorites"))

        if args.reuse_cache:
            open_favorites()
            wait_for("persisted favorite", lambda: osd_contains("Favorites", "Native mp3"))
            key("Ok")
            wait_for("favorite track details", lambda: osd_contains("Track details"))
            key("Green")
            wait_for("favorite removal persisted", lambda: not read_favorites())
            key("Back")
            wait_for("empty favorites view", lambda: osd_contains("Favorites") and not osd_contains("Favorites", "Native mp3"))
            print("native favorites persisted across restart and removal passed", flush=True)
        else:
            open_library()
            key("Down"); key("Down"); key("Down")
            wait_for("track selection for favorite", lambda: osd_contains("Music library", "All tracks"))
            key("Ok")
            wait_for("track for favorite", lambda: osd_contains("All tracks", "Native mp3"))
            key("Ok")
            wait_for("favorite details", lambda: osd_contains("Track details"))
            key("Green")
            wait_for("favorite stored", lambda: read_favorites() == [("fixture.mp3",)])
            key("Back")
            wait_for("return to all tracks", lambda: osd_contains("All tracks"))
            key("Back")
            wait_for("return to library home", lambda: osd_contains("Music library"))
            for _ in range(5):
                key("Down")
            wait_for("favorites entry", lambda: osd_contains("Music library", "Favorites"))
            key("Ok")
            wait_for("favorite displayed", lambda: osd_contains("Favorites", "Native mp3"))
            before = bytes_received()
            key("Blue")
            wait_for("favorite playback", lambda: bytes_received()[0]-before[0] > 50000)
            wait_for("favorite replay end", lambda: command("PLUG mp3 CURR")[0] == 550)
            assert bytes_received()[0]-before[0] == complete_pcm["mp3"]
            print("native OSD favorite storage and playback passed", flush=True)

        def open_playlists():
            open_library()
            for _ in range(6):
                key("Down")
            wait_for("playlists selection", lambda: osd_contains("Music library", "Music playlists"))
            key("Ok")
            wait_for("music playlists view", lambda: osd_contains("Music playlists"))

        if not args.reuse_cache:
            open_library()
            for _ in range(3):
                key("Down")
            wait_for("track selection for playlist", lambda: osd_contains("Music library", "All tracks"))
            key("Ok")
            wait_for("track for playlist", lambda: osd_contains("All tracks", "Native mp3"))
            key("Ok")
            wait_for("playlist track details", lambda: osd_contains("Track details"))
            def append_to_m(expected):
                key("Red")
                wait_for("playlist name editor", lambda: osd_contains("Add to playlist", "Playlist name"))
                key("Right"); key("6"); key("Ok"); key("Down")
                wait_for("playlist save selection", lambda: osd_contains("Add to playlist", "Save playlist"))
                key("Ok")
                wait_for("playlist entry committed", lambda: read_playlists() == expected)

            append_to_m([("m", "fixture.mp3")])
            key("Back")
            wait_for("return to track list", lambda: osd_contains("All tracks", "Native mp3"))
            key("Down")
            wait_for("second track", lambda: osd_contains("All tracks", "Native " + second_ext))
            key("Ok")
            wait_for("second track details", lambda: osd_contains("Track details"))
            append_to_m(list(reversed(stored_playlist)))
            open_playlists()
            wait_for("two track playlist", lambda: osd_contains("Music playlists", "m (2)"))
            key("Ok")
            wait_for("playlist track list", lambda: osd_contains("m", "Native mp3"))
            key("Down")
            wait_for("second playlist track", lambda: osd_contains("m", "Native " + second_ext))
            key("0")
            wait_for("playlist move options", lambda: osd_contains("Track options", "Move up"))
            key("Ok")
            wait_for("playlist reorder committed", lambda: read_playlists() == stored_playlist)
            key("Back")
            wait_for("return to named playlists", lambda: osd_contains("Music playlists", "m (2)"))
        else:
            open_playlists()
        wait_for("named playlist", lambda: osd_contains("Music playlists", "m (2)"))
        before = bytes_received()
        key("Blue")
        expected_pcm = complete_pcm["mp3"] + complete_pcm[second_ext]
        wait_for("named playlist playback", lambda: bytes_received()[0]-before[0] >= expected_pcm)
        wait_for("named playlist replay end", lambda: command("PLUG mp3 CURR")[0] == 550)
        assert bytes_received()[0]-before[0] == expected_pcm
        if args.reuse_cache:
            key("Ok")
            wait_for("playlist track list", lambda: osd_contains("m", "Native " + second_ext))
            key("Ok")
            wait_for("remove playlist track details", lambda: osd_contains("Track details"))
            key("Yellow")
            wait_for("playlist entry removed", lambda: read_playlists() == [("m", "fixture.mp3")])
            print("native named playlist order persisted across restart, played and removed track", flush=True)
        else:
            print("native named playlist created, reordered and played", flush=True)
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
entries = cache_entries()
decoders = {ext: fields["DecoderID"] for ext, fields in entries.items()}
assert all(value in ("SND", "MP3", "OGG") for value in decoders.values()), decoders
if args.specialized:
    assert decoders == {"mp3": "MP3", "ogg": "OGG"}, decoders
if previous_cache is not None:
    for ext, fields in entries.items():
        assert fields["DecoderID"] == previous_cache[ext]["DecoderID"], fields
        assert fields["Filesize"] == previous_cache[ext]["Filesize"], fields
    print("native cache restart and decoder identity roundtrip passed", flush=True)
print("native cache decoder identities:", decoders, flush=True)
print("native VDR catalog and playback smoke test passed", flush=True)
