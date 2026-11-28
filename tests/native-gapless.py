"""Native VDR sample-exact split FLAC transition test (no physical device)."""
import math
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import time

vdr, plugins, work = map(Path, sys.argv[1:4])
for name in ("config/plugins", "cache", "resource", "video", "audio"):
    (work / name).mkdir(parents=True, exist_ok=True)
config, audio = work / "config", work / "audio"
for name in ("sources.conf", "channels.conf"):
    shutil.copyfile(vdr / name, config / name)
(config / "plugins/mp3sources.conf").write_text(f"{audio};Gapless test;0\n")
(config / "svdrphosts.conf").write_text("127.0.0.1\n")
(config / "setup.conf").write_text(
    "PrimaryDVB = 1\nmp3.BgrScan = 0\nmp3.BackgrMode = 0\n"
    "mp3.TargetLevel = 0\nmp3.AudioMode = 0\nmp3.ReplayGainMode = 3\n"
    "mp3.AudioOutMode = 0\nmp3.AbortAtEOL = 1\nmp3.EnqueueSongs = 0\n"
    "mp3.InitLoopMode = 0\nmp3.InitShuffleMode = 0\nmp3.KeepSelect = 0\n"
)

# A non-period-aligned split with nonzero samples on both sides. Compare
# actual VDR LPCM output against the original signed big-endian stereo PCM.
split, frames = 96037, 192173
pcm = bytearray()
for i in range(frames):
    left = round(12000 * math.sin(2 * math.pi * 431 * i / 48000))
    right = round(9000 * math.cos(2 * math.pi * 617 * i / 48000))
    pcm.extend(struct.pack(">hh", left, right))
for number, part in enumerate((pcm[:split*4], pcm[split*4:]), 1):
    subprocess.run(
        ["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error",
         "-f", "s16be", "-ar", "48000", "-ac", "2", "-i", "pipe:0",
         "-c:a", "flac", "-metadata", f"title=Part {number}",
         "-metadata", "artist=CI", "-metadata", "album=Continuous",
         "-metadata", f"track={number}", str(audio / f"part{number}.flac")],
        input=part, check=True)
expected_hash=14695981039346656037
for byte in pcm:
    expected_hash=((expected_hash^byte)*1099511628211)&((1<<64)-1)
with socket.socket() as probe:
    probe.bind(("127.0.0.1",0))
    port=probe.getsockname()[1]
cmd=[str(vdr/"vdr"),"-D-","--no-kbd","-c",str(config),"-v",str(work/"video"),
     "--cachedir="+str(work/"cache"),"--resdir="+str(work/"resource"),"-E-",
     "-L",str(plugins),"-p",str(port),"-P","mp3testoutput","-P",
     f"mp3 --library-db={work/'music.db'} --cache={work/'cache'}"]
log_path=work/"vdr.log"
with log_path.open("w") as log:
    process=subprocess.Popen(cmd,stdin=subprocess.DEVNULL,stdout=log,stderr=subprocess.STDOUT,
                             env={**os.environ,"LC_ALL":"C.UTF-8"})
    def command(line):
        with socket.create_connection(("127.0.0.1",port),timeout=3) as sock:
            sock.settimeout(5)
            with sock.makefile("rwb") as stream:
                def reply():
                    while True:
                        raw=stream.readline()
                        assert raw,"unexpected SVDRP disconnect"
                        text=raw.decode("utf-8",errors="replace").rstrip("\r\n")
                        if len(text)>=4 and text[3]==" ":
                            return int(text[:3]),text[4:]
                assert reply()[0]==220
                stream.write((line+"\r\n").encode()); stream.flush()
                return reply()
    def wait(desc,fn,seconds=25):
        until=time.monotonic()+seconds
        while time.monotonic()<until:
            assert process.poll() is None,process.returncode
            if fn(): return
            time.sleep(0.1)  # test observer only
        raise AssertionError("timeout: "+desc)
    def ready():
        try: return command("PLUG mp3 LIBSTATUS")[0]==900
        except OSError: return False
    def ok(line,code=900):
        got,msg=command(line)
        assert got==code,(line,got,msg)
        return msg
    def osd(title,current=""):
        actual,selected=ok("PLUG mp3testoutput OSD").split("|",1)
        return actual==title and (not current or current in selected)
    def capture():
        return tuple(map(int,ok("PLUG mp3testoutput PCMRESULT").split()))
    try:
        wait("startup",ready,40)
        ok("PLUG mp3 LIBSCAN")
        wait("scan",lambda:"2 indexed" in ok("PLUG mp3 LIBSTATUS"))
        ok("PLUG mp3testoutput DELAY 5")
        ok(f"PLUG mp3testoutput PCMCAPTURE {split*4}")
        ok("PLUG mp3 MAIN",250)
        wait("root",lambda:osd("MP3","Music library"))
        ok("HITK Ok",250)
        wait("home",lambda:osd("Music library","Artists"))
        ok("HITK Down",250); ok("HITK Ok",250)
        wait("album",lambda:osd("Albums","Continuous"))
        ok("HITK Blue",250)
        wait("continuous PCM",lambda:capture()[0]>=len(pcm),40)
        wait("end",lambda:command("PLUG mp3 CURR")[0]==550)
        count,actual_hash,gap=capture()
        assert count==len(pcm) and actual_hash==expected_hash,(count,actual_hash,len(pcm),expected_hash)
        # Synthetic packet timing only, not acoustic gaplessness. Allow
        # normal runner scheduling jitter, but reject a stalled transition.
        assert 0<=gap<250000,gap
        print(f"native split FLAC sample-exact transition passed: {count} bytes, boundary packet interval {gap} us",flush=True)
    finally:
        if process.poll() is None:
            process.terminate()
            try: process.wait(timeout=20)
            except subprocess.TimeoutExpired:
                process.kill(); process.wait()
                raise AssertionError("VDR shutdown timed out")
        print(log_path.read_text(errors="replace")[-16000:],flush=True)
    assert process.returncode==0,process.returncode
log_text=log_path.read_text(errors="replace")
assert "using prefetched catalog decoder" in log_text,"next decoder was not prepared in time"
print("native next catalog decoder prefetch verified",flush=True)
