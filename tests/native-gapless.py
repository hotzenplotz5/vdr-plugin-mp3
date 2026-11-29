"""Native VDR split-track PCM regressions (no physical device)."""
import argparse
import math
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import time

parser=argparse.ArgumentParser()
parser.add_argument("vdr",type=Path)
parser.add_argument("plugins",type=Path)
parser.add_argument("work",type=Path)
parser.add_argument("--mode",choices=("flac","mp3","mixed","clip","controls"),default="flac")
args=parser.parse_args()
vdr,plugins,work=args.vdr,args.plugins,args.work
for name in ("config/plugins", "cache", "resource", "video", "audio"):
    (work / name).mkdir(parents=True, exist_ok=True)
config, audio = work / "config", work / "audio"
for name in ("sources.conf", "channels.conf"):
    shutil.copyfile(vdr / name, config / name)
(config / "plugins/mp3sources.conf").write_text(f"{audio};Gapless test;0\n")
(config / "svdrphosts.conf").write_text("127.0.0.1\n")
(config / "setup.conf").write_text(
    "PrimaryDVB = 1\nmp3.BgrScan = 0\nmp3.BackgrMode = 0\n"
    "mp3.TargetLevel = 0\nmp3.AudioMode = 0\n"
    f"mp3.ReplayGainMode = {1 if args.mode=='clip' else 3}\n"
    "mp3.Only48kHz = 1\n"
    "mp3.AudioOutMode = 0\nmp3.AbortAtEOL = 1\nmp3.EnqueueSongs = 0\n"
    f"mp3.InitLoopMode = {1 if args.mode=='controls' else 0}\n"
    "mp3.InitShuffleMode = 0\nmp3.KeepSelect = 0\n"
)

# A non-period-aligned split with nonzero samples on both sides.
split, frames=(480037,960173) if args.mode=="controls" else (96037,192173)
rates=(44100,32000) if args.mode=="mixed" else (48000,48000)
counts=(split,frames-split)
parts=[]
for number,(rate,frame_count) in enumerate(zip(rates,counts),1):
    part=bytearray()
    for i in range(frame_count):
        t=(i+(split if number==2 and rates[0]==rates[1] else 0))/rate
        left=round((30000 if args.mode=="clip" else 12000)*math.sin(2*math.pi*431*t))
        right=round(9000*math.cos(2*math.pi*617*t))
        part.extend(struct.pack(">hh",left,right))
    parts.append(part)
    ext="mp3" if args.mode=="mp3" else "flac"
    tags=["-metadata","REPLAYGAIN_TRACK_GAIN=+12 dB","-metadata","REPLAYGAIN_TRACK_PEAK=0.95"] if args.mode=="clip" else []
    subprocess.run(
        ["ffmpeg","-nostdin","-hide_banner","-loglevel","error",
         "-f","s16be","-ar",str(rate),"-ac","2","-i","pipe:0",
         "-c:a","libmp3lame" if ext=="mp3" else "flac",
         "-metadata",f"title=Part {number}","-metadata","artist=CI",
         "-metadata","album=Continuous","-metadata",f"track={number}"]+tags+
        [str(audio/f"part{number}.{ext}")],input=part,check=True)
pcm=b"".join(parts)
output_counts=[(n*48000+r-1)//r for n,r in zip(counts,rates)]
expected_bytes=sum(output_counts)*4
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
        ok(f"PLUG mp3testoutput PCMCAPTURE {output_counts[0]*4}")
        ok("PLUG mp3 MAIN",250)
        wait("root",lambda:osd("MP3","Music library"))
        ok("HITK Ok",250)
        wait("home",lambda:osd("Music library","Artists"))
        ok("HITK Down",250); ok("HITK Ok",250)
        wait("album",lambda:osd("Albums","Continuous"))
        ok("HITK Blue",250)
        wait("first decoded PCM",lambda:capture()[0]>10000)
        if args.mode=="controls":
            assert int(ok("PLUG mp3testoutput MP3CAP")) & 15 == 15
            def state():
                fields,name=ok("PLUG mp3testoutput MP3STATE").split("|",1)
                return list(map(int,fields.split())),name
            def control(action,value=0):
                assert ok(f"PLUG mp3testoutput MP3CMD {action} {value}")=="0"
            def current(name):
                fields,filename=state()
                return fields[0]==2 and fields[1]>0 and filename.endswith(name)
            # The queue selection can change before the decoder has started.
            # Observe actual Track events, not CURR (selected queue row).
            wait("part 1 started",lambda:current("part1.flac"))
            control(4); wait("manual next started",lambda:current("part2.flac"))
            control(5); wait("manual previous started",lambda:current("part1.flac"))
            before=capture()[0]
            wait("new part 1 PCM",lambda:capture()[0]>before+20000)
            control(2); wait("paused",lambda:state()[0][0]==3)
            paused=capture()[0]
            time.sleep(0.25)
            assert capture()[0]==paused
            control(1); wait("resumed",lambda:state()[0][0]==2)
            before_clear=int(ok("PLUG mp3testoutput CLEARS"))
            control(6,1)
            wait("seek clears output",lambda:int(ok("PLUG mp3testoutput CLEARS"))>before_clear)
            wait("seek event",lambda:"4,2," in ok("PLUG mp3testoutput MP3EVENTS"))
            wait("second track after seek",lambda:current("part2.flac"),40)
            wait("repeat wraps to first",lambda:current("part1.flac"),40)
            control(7,0); wait("loop off",lambda:state()[0][4]==0)
            control(8,1); wait("shuffle on",lambda:state()[0][5]==1)
            before=capture()[0]
            wait("shuffle playback continues",lambda:capture()[0]>before+10000)
            control(3); wait("stopped",lambda:state()[0][0]==0)
            flags,raw=ok("PLUG mp3testoutput MP3EVENTS").split("|",1)
            assert flags=="1 1 1",flags
            events=[list(map(int,row.split(","))) for row in raw.split(";") if row]
            assert {1,2,3,4,5}.issubset({e[0] for e in events}),events
            assert any(e[0]==5 and e[4]==2 for e in events),events
            assert any(e[0]==1 and e[1]==3 for e in events),events
            assert any(e[0]==1 and e[1]==0 for e in events),events
            print("native catalog controls and OSD-independent v1 event delivery/reentrant state passed",flush=True)
        else:
            wait("end",lambda:command("PLUG mp3 CURR")[0]==550,40)
            count,actual_hash,gap=capture()
            assert count==expected_bytes,(args.mode,count,expected_bytes)
            if args.mode=="flac": assert actual_hash==expected_hash,(actual_hash,expected_hash)
            if args.mode=="clip":
                peak,clipped=map(int,ok("PLUG mp3testoutput PCMPEAK").split())
                assert abs(peak-round(30000*0.999/0.95))<=2 and clipped==0,(peak,clipped)
                print(f"native peak-limited ReplayGain PCM peak {peak}, clipped {clipped} passed",flush=True)
            # Synthetic packet timing only, not acoustic gaplessness.
            assert 0<=gap<250000,gap
            print(f"native split {args.mode} transition passed: {count} bytes, boundary packet interval {gap} us",flush=True)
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
if args.mode=="mp3":
    # Dedicated libmad run, not sndfile (which already trims MP3 padding).
    assert log_text.count("validated Xing/LAME audible samples=")>=2,log_text[-1000:]
print("native next catalog decoder prefetch verified",flush=True)
