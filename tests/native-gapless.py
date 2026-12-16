"""Native VDR split-track PCM regressions (no physical device)."""
import argparse
import math
import os
from pathlib import Path
import shutil
import socket
import sqlite3
import struct
import subprocess
import sys
import time
from native_brainz_fixture import BrainzFixture, ORIGINAL, ALTERNATIVE

parser=argparse.ArgumentParser()
parser.add_argument("vdr",type=Path)
parser.add_argument("plugins",type=Path)
parser.add_argument("work",type=Path)
parser.add_argument("--mode",choices=("flac","mp3","mixed","clip","controls","services","disabled","large-osd","decoder-stall","mixed-soak","modern-info"),default="flac")
parser.add_argument("--alac",action="store_true",help="local ALAC through the native decoder fallback")
parser.add_argument("--wide-pcm",action="store_true",help="24-bit FLAC and device-negotiated native DVD LPCM")
parser.add_argument("--cached-online-cover",action="store_true",help="preseed exact release cover; no live provider traffic")
parser.add_argument("--cached-enriched-cover",action="store_true",help="preseed a verified untagged album assignment; no HTTP")
parser.add_argument("--io-stall-shim",type=Path,help="test-only preload for one scanner syscall stall (services mode)")
parser.add_argument("--decoder-stall-shim",type=Path,help="test-only preload for controlled libsndfile stalls")
parser.add_argument("--osd-baseline",action="store_true",help="retain original VDR input wait for the A/B latency diagnostic")
parser.add_argument("--soak-cycles",type=int,default=6,help="combined native workload cycles (mixed-soak only)")
parser.add_argument("--modern-layout-only",action="store_true",help="additional native geometry and disabled-lyrics focus acceptance")
parser.add_argument("--modern-size",choices=("sd","hd","fhd"),default="fhd")
args=parser.parse_args()
assert not args.wide_pcm or args.mode=='flac'
assert not args.alac or (args.mode=='flac' and not args.wide_pcm)
assert not args.modern_layout_only or args.mode=="modern-info"
assert args.modern_size=="fhd" or args.modern_layout_only
modern_width,modern_height,modern_cover_mode,modern_cover_bottom={
    "sd":(720,576,0,312),"hd":(1280,720,1,446),"fhd":(1920,1080,2,670)
}[args.modern_size]
assert 2<=args.soak_cycles<=120
assert not args.osd_baseline or args.mode=="large-osd"
assert (args.decoder_stall_shim is not None)==(args.mode=="decoder-stall")
assert not args.io_stall_shim or args.mode=="services"
assert not args.cached_online_cover or (args.mode=="services" and args.io_stall_shim)
assert not args.cached_enriched_cover or args.cached_online_cover
vdr,plugins,work=args.vdr,args.plugins,args.work
for name in ("config/plugins", "cache", "resource", "video", "audio"):
    (work / name).mkdir(parents=True, exist_ok=True)
config, audio = work / "config", work / "audio"
for name in ("sources.conf", "channels.conf"):
    shutil.copyfile(vdr / name, config / name)
(config / "plugins/mp3sources.conf").write_text(f"{audio};Gapless test;0\n")
(config / "svdrphosts.conf").write_text("127.0.0.1\n")
(config / "setup.conf").write_text(
    "PrimaryDVB = 1\nmp3.BgrScan = 0\n"
    + ("mp3.BackgrMode = 2\nmp3.ModernReplay = 1\nmp3.AmbientReplay = 0\nmp3.DefaultReplayView = 0\nmp3.LyricsEnabled = 1\nmp3.OnlineLyrics = 0\n" if args.mode=="modern-info" else "mp3.BackgrMode = 0\n") +
    (f"mp3.CoverMode = {modern_cover_mode}\nmp3.LyricsEnabled = 0\n" if args.modern_layout_only else "") +
    ("mp3.LyricsEnabled = 1\nmp3.OnlineLyrics = 0\n" if args.mode=="services" else "") +
    "mp3.TargetLevel = 0\nmp3.AudioMode = 0\n"
    f"mp3.ReplayGainMode = {1 if args.mode=='clip' else 3}\n"
    "mp3.Only48kHz = 1\n"
    "mp3.AudioOutMode = 0\nmp3.AbortAtEOL = 1\nmp3.EnqueueSongs = 0\n"
    f"mp3.InitLoopMode = {1 if args.mode in ('controls','modern-info') else 0}\n"
    "mp3.InitShuffleMode = 0\nmp3.KeepSelect = 0\n"
)

# A non-period-aligned split with nonzero samples on both sides.
split, frames=(1440037,2880173) if args.mode=="modern-info" else (480037,960173) if args.mode in ("controls","mixed-soak") else (96037,192173)
rates=(44100,32000) if args.mode=="mixed" else (48000,48000)
counts=(split,frames-split)
parts=[]
wide_expected=bytearray()
for number,(rate,frame_count) in enumerate(zip(rates,counts),1):
    part=bytearray()
    for i in range(frame_count):
        t=(i+(split if number==2 and rates[0]==rates[1] else 0))/rate
        left=round((30000 if args.mode=="clip" else 12000)*math.sin(2*math.pi*431*t))
        right=round(9000*math.cos(2*math.pi*617*t))
        if args.wide_pcm:
            # Exercise real low bytes, not a 16-bit signal in a wider container.
            # The last odd frame is intentionally representable in S16.
            vals=[left*256+(i%251 if i+1<frame_count else 0),
                  right*256+((i*3)%253 if i+1<frame_count else 0)]
            part.extend(struct.pack(">ii",*(v*256 for v in vals)))
            for value in vals:
                wide_expected.extend(value.to_bytes(3,"big",signed=True))
        else:
            part.extend(struct.pack(">hh",left,right))
    parts.append(part)
    ext="m4a" if args.alac else "mp3" if args.mode=="mp3" else "flac"
    tags=["-metadata","REPLAYGAIN_TRACK_GAIN=+12 dB","-metadata","REPLAYGAIN_TRACK_PEAK=0.95"] if args.mode=="clip" else []
    if args.cached_enriched_cover:
        tags += ["-metadata","disc=1"]
    if args.cached_online_cover and not args.cached_enriched_cover and number==2:
        tags += ["-metadata","MUSICBRAINZ_ALBUMID=76df3287-6cda-33eb-8e9a-044b5e15ffdd"]
    subprocess.run(
        ["ffmpeg","-nostdin","-hide_banner","-loglevel","error",
         "-f","s32be" if args.wide_pcm else "s16be","-ar",str(rate),"-ac","2","-i","pipe:0",
         "-c:a","alac" if args.alac else "libmp3lame" if ext=="mp3" else "flac",
         "-metadata",f"title=Part {number}","-metadata","artist=CI",
         "-metadata","album=Continuous","-metadata",f"track={number}"]+tags+
        [str(audio/f"part{number}.{ext}")],input=part,check=True)
if args.mode=="modern-info":
    subprocess.run(["ffmpeg","-nostdin","-hide_banner","-loglevel","error",
                    "-f","lavfi","-i","color=c=red:s=96x96","-frames:v","1",
                    "-threads","1",str(audio/"cover.png")],check=True)
    (audio/"part1.lrc").write_text(
        "[00:00.00]First fixture\n[00:02.00]Second fixture\n"
        "[00:04.00]Third fixture\n[00:06.00]Fourth fixture\n[00:08.00]Fifth fixture\n")
    (audio/"part2.txt").write_text("".join(f"Plain fixture line {n:02d}\n" for n in range(1,31)))
if args.mode=="services":
    (audio/"part1.lrc").write_text("[00:00.00]First fixture\n[00:01.00]Second fixture\n")
pcm=bytes(wide_expected) if args.wide_pcm else b"".join(parts)
output_counts=[(n*48000+r-1)//r for n,r in zip(counts,rates)]
sample_frame_bytes=6 if args.wide_pcm else 4
expected_bytes=sum(output_counts)*sample_frame_bytes
expected_hash=14695981039346656037
for byte in pcm:
    expected_hash=((expected_hash^byte)*1099511628211)&((1<<64)-1)
with socket.socket() as probe:
    probe.bind(("127.0.0.1",0))
    port=probe.getsockname()[1]
cmd=[str(vdr/"vdr"),"-D-","--no-kbd","-c",str(config),"-v",str(work/"video"),
     "--cachedir="+str(work/"cache"),"--resdir="+str(work/"resource"),"-E-",
     "-L",str(plugins),"-p",str(port),"-P","mp3testoutput","-P",
     f"mp3 --cache={work/'cache'}"+("" if args.mode=="disabled" else f" --library-db={work/'music.db'}")]
log_path=work/"vdr.log"
if args.cached_online_cover:
    cover_cache=work.resolve()/"online-cover.db"
    fixture=work/"online-fixture.png"
    subprocess.run(["ffmpeg","-nostdin","-hide_banner","-loglevel","error",
                    "-f","lavfi","-i","color=c=blue:s=96x64","-frames:v","1",
                    "-threads","1",str(fixture)],check=True)
    with sqlite3.connect(cover_cache) as db:
        db.execute(f"PRAGMA application_id={0x4d503343}")
        db.execute("CREATE TABLE caa_front500_v1(mbid TEXT PRIMARY KEY, image BLOB, expires INTEGER NOT NULL, accessed INTEGER NOT NULL) WITHOUT ROWID")
        db.execute("INSERT INTO caa_front500_v1 VALUES(?,?,?,?)",
                   ("76df3287-6cda-33eb-8e9a-044b5e15ffdd",fixture.read_bytes(),int(time.time())+86400,int(time.time())))
    cmd[-1]+=" --online-cover-cache="+str(cover_cache)
    if args.cached_enriched_cover:
        assignment_db=work.resolve()/"enrichment.db"
        cmd[-1]+=" --online-enrichment-db="+str(assignment_db)
        alternate_cover=work/"alternate-fixture.png"
        subprocess.run(["ffmpeg","-nostdin","-hide_banner","-loglevel","error",
                        "-f","lavfi","-i","color=c=green:s=128x64","-frames:v","1",
                        "-threads","1",str(alternate_cover)],check=True)
        with sqlite3.connect(cover_cache) as db:
            db.execute("INSERT INTO caa_front500_v1 VALUES(?,?,?,?)",
                       (ALTERNATIVE,alternate_cover.read_bytes(),int(time.time())+86400,int(time.time())))
stall_env={"MP3_TEST_REPLAY_OSD":"1","MP3_TEST_REPLAY_SIZE":args.modern_size,"MP3_TEST_REPLAY_DUMP":str(work.resolve())} if args.mode=="modern-info" else {}
if args.io_stall_shim:
    arm, fifo, entered=(work.resolve()/name for name in ("io-arm","io-fifo","io-entered"))
    os.mkfifo(fifo,0o600)
    stall_env={"LD_PRELOAD":str(args.io_stall_shim.resolve()),
               "MP3_TEST_IO_ARM":str(arm),"MP3_TEST_IO_FIFO":str(fifo),
               "MP3_TEST_IO_ENTERED":str(entered)}
if args.decoder_stall_shim:
    read_arm,open_arm,seek_arm,decoder_fifo,decoder_entered,decoder_returned=(work.resolve()/name for name in
        ("decoder-read-arm","decoder-open-arm","decoder-seek-arm","decoder-fifo","decoder-entered","decoder-returned"))
    os.mkfifo(decoder_fifo,0o600)
    stall_env={"LD_PRELOAD":str(args.decoder_stall_shim.resolve()),
               "MP3_TEST_DECODER_READ_ARM":str(read_arm),"MP3_TEST_DECODER_OPEN_ARM":str(open_arm),
               "MP3_TEST_DECODER_SEEK_ARM":str(seek_arm),
               "MP3_TEST_DECODER_FIFO":str(decoder_fifo),"MP3_TEST_DECODER_ENTERED":str(decoder_entered),
               "MP3_TEST_DECODER_RETURNED":str(decoder_returned)}
if args.cached_online_cover:
    stall_env["MP3_TEST_NO_ONLINE_HTTP"]="1"
brainz_fixture=BrainzFixture(work) if args.cached_enriched_cover else None
if brainz_fixture:
    stall_env.update(brainz_fixture.env)
with log_path.open("w") as log:
    process=subprocess.Popen(cmd,stdin=subprocess.DEVNULL,stdout=log,stderr=subprocess.STDOUT,
                             env={**os.environ,**stall_env,"LC_ALL":"C.UTF-8",
                                  **({"MP3_TEST_LPCM24":"1"} if args.wide_pcm else {}),
                                  "VDR_MP3_TEST_OSD_TIMING":("baseline" if args.osd_baseline else "fast") if args.mode=="large-osd" else ""})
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
        try: return command("PLUG mp3testoutput MP3CAP")[0]==900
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
        if args.mode!="disabled":
            if args.mode=="services": assert ok("PLUG mp3testoutput MP3SCAN 1")=="0"
            else: ok("PLUG mp3 LIBSCAN")
            wait("scan",lambda:"2 indexed" in ok("PLUG mp3 LIBSTATUS"))
        ok("PLUG mp3testoutput DELAY 5")
        ok(f"PLUG mp3testoutput PCMCAPTURE {output_counts[0]*sample_frame_bytes}")
        if args.mode=="disabled":
            assert ok("PLUG mp3testoutput MP3CAP")=="7"
            for request in ("MP3QUERY 1 10 0 0 0", "MP3CATPLAY 1 1 0",
                            "MP3EDIT 1 1 0 1", "MP3ART 1"):
                assert ok("PLUG mp3testoutput "+request)=="0 1",request
            assert ok("PLUG mp3testoutput MP3SCAN 1")=="1"
            assert command("PLUG mp3 LIBSTATUS")[0]==550
            assert command("PLUG mp3 LIBIDENTIFY 1")[0]==550
            assert command("PLUG mp3 LIBONLINE ON")[0]==550
            assert command("PLUG mp3 LIBCOVERCLEAR")[0]==550
            ok(f"PLUG mp3 PLAY {audio/'part1.flac'}")
            wait("classic PCM with library disabled",lambda:capture()[0]>10000)
            wait("classic end",lambda:command("PLUG mp3 CURR")[0]==550)
            assert capture()[0]==output_counts[0]*4
            assert not (work/"music.db").exists()
            print("native disabled library service contract and classic PCM passed",flush=True)
        elif args.mode=="modern-info":
            # Real native setup hierarchy and per-section commit/cancel.
            def select(text):
                for _ in range(30):
                    if text in ok("PLUG mp3testoutput OSD").split("|",1)[1]:
                        return
                    ok("HITK Down",250)
                    time.sleep(0.15)
                raise AssertionError("setup selection: "+text)
            def config_value(name):
                for line in (config/"setup.conf").read_text().splitlines():
                    key,sep,value=line.partition("=")
                    if sep and key.strip()==name:return value.strip()
                return None
            ok("HITK Setup",250)
            wait("VDR setup",lambda:ok("PLUG mp3testoutput OSD").startswith("Setup - VDR"))
            select("Plugins")
            ok("HITK Ok",250)
            wait("plugin list",lambda:ok("PLUG mp3testoutput OSD").startswith("Setup - Plugins"))
            select("mp3 (")
            ok("HITK Ok",250)
            wait("MP3 categories",lambda:"Playback ..." in ok("PLUG mp3testoutput OSD"))
            for group in ("Playback","Display","Music library and navigation","Lyrics","Online services",
                          "Classic playback","Advanced settings"):
                assert group in ok("PLUG mp3testoutput OSDROWS"),group
            ok("HITK Ok",250)
            wait("playback setup",lambda:osd("Playback","Initial loop mode"))
            select("Initial shuffle mode")
            original=ok("PLUG mp3testoutput OSD").split("|",1)[1]
            ok("HITK Right",250)
            wait("changed draft",lambda:ok("PLUG mp3testoutput OSD").split("|",1)[1]!=original)
            ok("HITK Back",250)
            wait("categories after cancel",lambda:"Playback ..." in ok("PLUG mp3testoutput OSD"))
            ok("HITK Ok",250)
            wait("playback reopened",lambda:osd("Playback","Initial loop mode"))
            select("Initial shuffle mode")
            assert ok("PLUG mp3testoutput OSD").split("|",1)[1]==original
            ok("HITK Right",250)
            wait("new draft",lambda:ok("PLUG mp3testoutput OSD").split("|",1)[1]!=original)
            ok("HITK Ok",250)
            wait("categories after save",lambda:"Playback ..." in ok("PLUG mp3testoutput OSD"))
            wait("saved shuffle value",lambda:config_value("mp3.InitShuffleMode")=="1")
            ok("HITK Ok",250)
            wait("playback reopened again",lambda:osd("Playback","Initial loop mode"))
            select("Initial shuffle mode")
            ok("HITK Left",250)
            wait("restore draft",lambda:ok("PLUG mp3testoutput OSD").split("|",1)[1]==original)
            ok("HITK Ok",250)
            wait("restore original config",lambda:config_value("mp3.InitShuffleMode")=="0")
            wait("categories after restore",lambda:"Playback ..." in ok("PLUG mp3testoutput OSD"))
            # HITK Setup opens cMenuMain(osSetup), not a standalone setup.
            # Verify each level, including the main menu, before closing it.
            for title in ("Setup - Plugins","Setup - VDR","VDR|"):
                ok("HITK Back",250)
                wait("Back to "+title,lambda:ok("PLUG mp3testoutput OSD").startswith(title))
            ok("HITK Back",250)
            wait("setup fully closed",lambda:ok("PLUG mp3testoutput OSD").startswith("|"))
            print("native categorized setup navigation, cancel, save and reopen PASS",flush=True)
            # Start from the actual album menu, not a service call: the
            # asynchronous successful selection must close the entire menu.
            ok("PLUG mp3testoutput DELAY 30")
            ok("PLUG mp3 MAIN",250)
            wait("MP3 root",lambda:osd("MP3","Music library"))
            ok("HITK Ok",250)
            wait("library home",lambda:osd("Music library","Artists"))
            ok("HITK Down",250)
            wait("album category",lambda:osd("Music library","Albums"))
            ok("HITK Ok",250)
            wait("album selected",lambda:osd("Albums","Continuous"))
            wait("native album cover pixels rendered",lambda:ok("PLUG mp3testoutput LIBRARYCOVER")=="1")
            assert ok("PLUG mp3testoutput LIBRARYTRACKCOUNT")=="Tracks: 2"
            assert ok("PLUG mp3testoutput LIBRARYDUMP")=="Rendered album frame"
            assert (work/"library.bgra").stat().st_size==modern_width*modern_height*4
            subprocess.run(["ffmpeg","-nostdin","-hide_banner","-loglevel","error","-y",
                "-f","rawvideo","-pixel_format","bgra","-video_size",f"{modern_width}x{modern_height}",
                "-i",str(work/"library.bgra"),"-frames:v","1","-threads","1",str(work/"album-browser.png")],check=True)
            assert (work/"album-browser.png").read_bytes()[:8]==b"\x89PNG\r\n\x1a\n"
            ok("HITK Blue",250)
            wait("album selection closes menu",lambda:ok("PLUG mp3testoutput OSD").startswith("|"))
            wait("catalog playback",lambda:capture()[0]>10000)
            def still():
                return tuple(map(int,ok("PLUG mp3testoutput STILL").split()))
            wait("left cover delivered",lambda:still()[0]>=1 and still()[2:]==(modern_width,modern_height)
                 and ok("PLUG mp3testoutput STILLPES")=="1")
            left=still()
            def panel():
                return ok("PLUG mp3testoutput REPLAYOSD")
            def expect_panel(desc,predicate,seconds=25):
                try:
                    wait(desc,lambda:predicate(panel()),seconds)
                except AssertionError as exc:
                    raise AssertionError(f"{desc}: panel={panel()!r}, menu={ok('PLUG mp3testoutput OSD')!r}, still={still()}") from exc
            def focus():
                return ok("PLUG mp3testoutput REPLAYFOCUS")
            def fields():
                return list(map(int,ok("PLUG mp3testoutput MP3STATE").split("|",1)[0].split()))
            def move(key,label):
                ok("HITK "+key,250)
                wait("focus "+label,lambda:focus()==label)
            def elapsed():
                # MP3STATE carries the position at the last state/track/seek
                # event, not a continuously updated playhead. Read the actual
                # rendered elapsed clock (first of the two mm:ss labels).
                clocks=[]
                for label in panel().split("|"):
                    minutes,sep,seconds=label.partition(":")
                    if sep and minutes.isdigit() and len(seconds)==2 and seconds.isdigit():
                        clocks.append(int(minutes)*60+int(seconds))
                # Both rendered clock labels must be independently observed.
                if len(clocks)!=2 or not 0<=clocks[0]<=clocks[1]:
                    return -1
                return clocks[0]
            expect_panel("truecolor transparent Now Playing",lambda p:p.startswith("32 1|") and "Part " in p and "Continuous" in p and "Music" in p and "Stop" in p)
            wait("initial transport focus",lambda:focus()=="Pause")
            # Compose the actual VDR pixmap pixels and device-bound MPEG
            # still, not a separately drawn mockup.
            assert ok("PLUG mp3testoutput REPLAYDUMP")=="Rendered replay frame"
            geometry=list(map(int,ok("PLUG mp3testoutput REPLAYGEOMETRY").split()))
            gw,gh,gx,gy,pw,ph,progress_y=geometry
            assert (gw,gh)==(modern_width,modern_height),geometry
            assert gx>=0 and gy>=0 and gx+pw<=gw and gy+ph<=gh,geometry
            assert pw>=gw*3//5 and progress_y>=modern_cover_bottom+gh//40,geometry
            assert (work/"osd.bgra").stat().st_size==modern_width*modern_height*4
            # Verify rendered alpha pixels, not just draw-call metadata.
            pixels=(work/"osd.bgra").read_bytes()
            assert any(pixels[3::4]) and not all(pixels[3::4]),"missing transparent/painted framebuffer pixels"
            # Inspect the actual native framebuffer, not just label callbacks.
            # Both rows must use the same capsule geometry with transparent
            # corners/gutters, cyan focus and separate mint active styling.
            row=max(24,min(gh//12,(gy+ph-modern_cover_bottom)*3//10))
            controls_y=gy+ph-2*row
            def region(x1,y1,x2,y2):
                return b"".join(pixels[(y*gw+x1)*4:(y*gw+x2)*4] for y in range(y1,y2))
            transport=region(gx,controls_y,gx+pw,controls_y+row)
            secondary=region(gx,controls_y+row,gx+pw,controls_y+2*row)
            assert transport.count(bytes.fromhex("eff580ff"))>=row//3,"missing visible focused transport pill"
            assert secondary.count(bytes.fromhex("bde675ff"))>=row//3,"missing active view pill"
            gap=max(4,pw//145)
            for col in range(6):
                x1=gx+pw*col//6+gap
                x2=gx+pw*(col+1)//6-gap
                masks=[]
                for level in range(2):
                    y1=controls_y+level*row
                    cell=region(x1,y1,x2,y1+row)[3::4]
                    mask=bytes(bool(p) for p in cell)
                    assert sum(mask)>(x2-x1)*row//3,(col,level,"missing capsule fill")
                    assert mask[0]==mask[x2-x1-1]==mask[-1]==0,(col,level,"opaque corners")
                    masks.append(mask)
                assert masks[0]==masks[1],(col,"different capsule geometry")
            print("native identical capsule rows, focus/active colors and transparent spacing PASS",flush=True)
            subprocess.run(["ffmpeg","-nostdin","-hide_banner","-loglevel","error","-y",
                "-i",str(work/"still.m2v"),"-f","rawvideo","-pixel_format","bgra",
                "-video_size",f"{modern_width}x{modern_height}","-i",str(work/"osd.bgra"),
                "-filter_complex_threads","1","-filter_complex","[0:v][1:v]overlay=format=rgb",
                "-frames:v","1","-threads","1",str(work/"now-playing.png")],check=True)
            assert (work/"now-playing.png").read_bytes()[:8]==b"\x89PNG\r\n\x1a\n"
            print("native actual Now Playing framebuffer PNG exported",flush=True)
            if args.modern_layout_only:
                # The disabled Lyrics cell must be skipped on the actual OSD.
                move("Down","Cover")
                move("Left","Player")
                move("Up","Previous")
                move("Right","Rewind")
                move("Right","Pause")
                move("Right","Stop")
                move("Right","Forward")
                move("Right","Next")
                # The shared native prefetch acceptance check below requires
                # consuming the prepared decoder, not merely preparing it.
                # Exercise Next at every resolution before testing Stop.
                wait("layout playback established",lambda:3<=elapsed()<=25)
                old_id=fields()[1]
                old_track=fields()[2]
                ok("HITK Ok",250)
                wait("layout next queue selection",lambda:fields()[2]!=old_track)
                wait("layout next decoder active",lambda:fields()[0]==2 and fields()[1]>0 and fields()[1]!=old_id)
                wait("layout next focus preserved",lambda:focus()=="Next")
                move("Left","Forward")
                move("Left","Stop")
                ok("HITK Ok",250)
                wait("layout fixture stopped",lambda:command("PLUG mp3 CURR")[0]==550)
                wait("layout Stop restores album browsing",lambda:osd("Albums","Continuous"))
                wait("layout Stop restores album cover",lambda:ok("PLUG mp3testoutput LIBRARYCOVER")=="1")
                assert ok("PLUG mp3testoutput LIBRARYTRACKCOUNT")=="Tracks: 2"
                print(f"native {modern_width}x{modern_height} geometry and disabled lyric focus PASS {geometry}",flush=True)
            else:
                ok("HITK Ok",250)
                wait("graphical pause",lambda:fields()[0]==3 and focus()=="Play")
                paused=capture()[0]
                time.sleep(0.3)
                assert capture()[0]==paused
                ok("HITK Ok",250)
                wait("graphical resume",lambda:fields()[0]==2 and focus()=="Pause")
                wait("resumed PCM",lambda:capture()[0]>paused)
                move("Down","Cover")
                move("Left","Lyrics")
                ok("HITK Ok",250)
                expect_panel("lyrics rendered in real OSD",lambda p:p.startswith("32 1|") and "Synchronized" in p and "fixture" in p and "Music" in p)
                wait("active timed cue highlighted",lambda:"fixture" in ok("PLUG mp3testoutput REPLAYACTIVE"))
                previous=ok("PLUG mp3testoutput REPLAYACTIVE")
                wait("active timed cue advances",lambda:"fixture" in ok("PLUG mp3testoutput REPLAYACTIVE")
                     and ok("PLUG mp3testoutput REPLAYACTIVE")!=previous,35)
                move("Right","Cover")
                ok("HITK Ok",250)
                wait("centered cover",lambda:still()[0]>left[0] and still()[1]!=left[1])
                centered=still()
                wait("cover view closes panel",lambda:panel()=="0 0")
                wait("cover controls visible",lambda:ok("PLUG mp3testoutput REPLAYHINT")=="1")
                wait("cover controls expire",lambda:ok("PLUG mp3testoutput REPLAYHINT")=="0",15)
                ok("HITK Ok",250)
                wait("OK reveals controls without executing",lambda:ok("PLUG mp3testoutput REPLAYHINT")=="1" and focus()=="Cover")
                move("Right","Music")
                before=capture()[0]
                ok("HITK Ok",250)
                wait("direct library from cover",lambda:osd("Music library","Artists"))
                wait("music continues in library",lambda:capture()[0]>before)
                select("Return to playback")
                ok("HITK Ok",250)
                wait("return closes library",lambda:ok("PLUG mp3testoutput OSD").startswith("|"))
                ok("HITK Info",250)
                wait("Info restored left cover",lambda:still()[0]>centered[0] and still()[1]==left[1])
                expect_panel("Now Playing panel restored",lambda p:p.startswith("32 1|") and "Continuous" in p and "fixture" not in p)
                before=capture()[0]
                ok("HITK Back",250)
                wait("Back opens library",lambda:osd("Music library","Artists"))
                wait("Back preserves active playback",lambda:capture()[0]>before)
                ok("HITK Back",250)
                expect_panel("Back from library restores playback",lambda p:p.startswith("32 1|") and "Continuous" in p)
                # Exercise each view and mode action via actual cursor events.
                move("Right","Repeat")
                loop=fields()[4]
                ok("HITK Ok",250)
                wait("graphical repeat",lambda:fields()[4]!=loop)
                ok("HITK Ok",250)
                wait("repeat restored",lambda:fields()[4]==loop)
                move("Right","Shuffle")
                shuffle=fields()[5]
                ok("HITK Ok",250)
                wait("graphical shuffle",lambda:fields()[5]!=shuffle)
                ok("HITK Ok",250)
                wait("shuffle restored",lambda:fields()[5]==shuffle)
                move("Right","Player")
                ok("HITK Ok",250)
                expect_panel("graphical Now Playing",lambda p:p.startswith("32 1|") and "Continuous" in p)
                move("Up","Previous")
                wait("previous restart position",lambda:3<=elapsed()<=25)
                restart_at=elapsed()
                old_id=fields()[1]
                before=int(ok("PLUG mp3testoutput CLEARS"))
                print(f"native previous before: elapsed={restart_at}, track={old_id}, clears={before}",flush=True)
                ok("HITK Ok",250)
                wait("graphical previous/restart",lambda:int(ok("PLUG mp3testoutput CLEARS"))>before)
                wait("same track clock restarted",lambda:0<=elapsed()<restart_at and fields()[1]==old_id)
                move("Right","Rewind")
                wait("rewind position",lambda:4<=elapsed()<=25)
                rewind_at=elapsed()
                before=int(ok("PLUG mp3testoutput CLEARS"))
                ok("HITK Ok",250)
                wait("graphical rewind",lambda:int(ok("PLUG mp3testoutput CLEARS"))>before)
                wait("rewind clock moved back",lambda:0<=elapsed()<rewind_at)
                move("Right","Pause")
                move("Right","Stop")
                move("Right","Forward")
                forward_at=elapsed()
                assert forward_at>=0
                before=int(ok("PLUG mp3testoutput CLEARS"))
                ok("HITK Ok",250)
                wait("graphical forward",lambda:int(ok("PLUG mp3testoutput CLEARS"))>before)
                wait("forward clock moved ahead",lambda:elapsed()>=forward_at+2)
                pos=elapsed()
                wait("progress update",lambda:elapsed()>pos)
                assert focus()=="Forward"
                move("Right","Next")
                track=fields()[2]
                old_id=fields()[1]
                ok("HITK Ok",250)
                wait("graphical next track",lambda:fields()[2]!=track)
                wait("next track decoder ready",lambda:fields()[0]==2 and fields()[1]>0 and fields()[1]!=old_id)
                wait("focus preserved across next",lambda:focus()=="Next")
                def plain_track():
                    return ok("PLUG mp3testoutput MP3STATE").split("|",1)[1].endswith("part2.flac")
                # Ensure the plain-lyrics fixture is the actual decoder track,
                # not just the queue row that changes before decoder handover.
                if not plain_track():
                    ok("HITK Ok",250)
                wait("plain fixture selected",plain_track)
                move("Down","Shuffle")
                move("Left","Repeat")
                move("Left","Music")
                move("Left","Cover")
                move("Left","Lyrics")
                ok("HITK Ok",250)
                expect_panel("plain lyrics",lambda p:"Unsynchronized" in p and "Plain fixture line 01" in p)
                move("Up","Rewind")
                ok("HITK Up",250)
                wait("lyrics scroll focus",lambda:"Unsynchronized" in focus())
                ok("HITK Down",250)
                expect_panel("manual scroll with cursor",lambda p:"Plain fixture line 02" in p and "Plain fixture line 01" not in p)
                ok("HITK Ok",250)
                wait("return focus to transport",lambda:focus()=="Rewind")
                move("Right","Pause")
                move("Right","Stop")
                ok("HITK Ok",250)
                wait("graphical stopped",lambda:command("PLUG mp3 CURR")[0]==550)
                wait("graphical Stop restores album browsing",lambda:osd("Albums","Continuous"))
                wait("graphical Stop restores album cover",lambda:ok("PLUG mp3testoutput LIBRARYCOVER")=="1")
                print("native graphical cursor controls all twelve actions, stable focus, timed lyrics and library return PASS",flush=True)
                # Add a second real album only after all existing two-track
                # playback assertions. Distinct cover colors prove selection
                # changes and contextual return, not just label callbacks.
                second=audio/"second"
                second.mkdir()
                subprocess.run(["ffmpeg","-nostdin","-hide_banner","-loglevel","error",
                    "-f","lavfi","-i","sine=frequency=617:sample_rate=48000","-t","10","-ac","2","-c:a","flac",
                    "-metadata","title=Second song","-metadata","artist=CI","-metadata","album=Second album",
                    str(second/"song.flac")],check=True)
                subprocess.run(["ffmpeg","-nostdin","-hide_banner","-loglevel","error",
                    "-f","lavfi","-i","color=c=blue:s=96x96","-frames:v","1","-threads","1",str(second/"cover.png")],check=True)
                ok("PLUG mp3 LIBSCAN FULL")
                wait("second album scanned",lambda:"3 indexed" in ok("PLUG mp3 LIBSTATUS"))
                ok("HITK Yellow",250)
                wait("refreshed album selection",lambda:osd("Albums","Continuous") and "Second album" in ok("PLUG mp3testoutput OSDROWS"))
                ok("HITK Down",250)
                wait("second album focus",lambda:osd("Albums","Second album"))
                wait("second blue cover",lambda:ok("PLUG mp3testoutput LIBRARYCOVER")=="2")
                assert ok("PLUG mp3testoutput LIBRARYTRACKCOUNT")=="Tracks: 1"
                ok("HITK Ok",250)
                wait("second album tracks",lambda:osd("Second album","Second song"))
                ok("HITK Back",250)
                wait("Back restores second album focus and cover",lambda:osd("Albums","Second album") and ok("PLUG mp3testoutput LIBRARYCOVER")=="2")
                ok("HITK Back",250)
                wait("album browser Back to library home",lambda:osd("Music library","Artists"))
                ok("HITK Ok",250)
                wait("artist selected",lambda:osd("Artists","CI"))
                ok("HITK Ok",250)
                wait("artist album cover list",lambda:osd("CI","Continuous") and ok("PLUG mp3testoutput LIBRARYCOVER")=="1")
                ok("HITK Down",250)
                wait("artist second album and cover",lambda:osd("CI","Second album") and ok("PLUG mp3testoutput LIBRARYCOVER")=="2")
                ok("HITK Blue",250)
                expect_panel("second album replay",lambda p:p.startswith("32 1|") and "Second song" in p)
                ok("HITK Stop",250)
                wait("dedicated Stop stops playback",lambda:command("PLUG mp3 CURR")[0]==550)
                wait("dedicated Stop restores artist album focus and cover",lambda:osd("CI","Second album") and ok("PLUG mp3testoutput LIBRARYCOVER")=="2")
                assert ok("PLUG mp3testoutput LIBRARYTRACKCOUNT")=="Tracks: 1"
                print("native artist album browsing, distinct cover pixels, track-list Back and dedicated Stop context PASS",flush=True)
        elif args.mode=="mixed-soak":
            # Use two real lossless files. Large synthetic catalog paging is
            # covered independently by large-osd; never play fake paths.
            import statistics
            with sqlite3.connect(work/"music.db") as db:
                tracks=db.execute("SELECT id,path FROM tracks ORDER BY path").fetchall()
            assert len(tracks)==2,tracks
            first,second=[row[0] for row in tracks]
            def request(line,result,count=None):
                rid,status=map(int,ok("PLUG mp3testoutput "+line).split())
                assert rid>0 and status==0,(line,rid,status)
                wait(line,lambda:ok("PLUG mp3testoutput "+result).startswith(str(rid)+" "))
                header,*rows=ok("PLUG mp3testoutput "+result).split("|")
                values=list(map(int,header.split()))
                assert values[:2]==[rid,0],(line,values)
                if count is not None: assert values[-1]==count,(line,values)
                return rows
            def state():
                return list(map(int,ok("PLUG mp3testoutput MP3STATE").split("|",1)[0].split()))
            def stats():
                values={}
                for line in Path(f"/proc/{process.pid}/status").read_text().splitlines():
                    if line.startswith(("VmRSS:","Threads:")):
                        k,v=line.split(":",1)
                        values[k]=int(v.split()[0])
                assert set(values)=={"VmRSS","Threads"},values
                values["FDs"]=len(list(Path(f"/proc/{process.pid}/fd").iterdir()))
                return values
            key_ms=[]
            def key(key,title,selection=""):
                start=time.monotonic()
                ok("HITK "+key,250)
                wait(f"soak {key} {title}",lambda:osd(title,selection))
                key_ms.append((time.monotonic()-start)*1000)
            ok("PLUG mp3testoutput DELAY 20")
            start_soak=time.monotonic()
            snapshots=[]
            for cycle in range(args.soak_cycles):
                # Full album with actual transition, no shortened audio to
                # mask queue/player leaks. Slow only the test sink.
                ok("PLUG mp3testoutput PCMCAPTURE 0")
                request(f"MP3ALBUM {audio}","MP3CATPLAYRESULT",2)
                wait(f"cycle {cycle} PCM",lambda:capture()[0]>10000)
                assert state()[0]==2
                before_pcm=capture()[0]
                ok("PLUG mp3 MAIN",250)
                wait("soak root",lambda:osd("MP3","Music library"))
                key("Ok","Music library","Artists")
                for _ in range(3): ok("HITK Down",250)
                wait("soak all tracks",lambda:osd("Music library","All tracks"))
                key("Ok","All tracks","Part 1")
                key("Down","All tracks","Part 2")
                key("Up","All tracks","Part 1")
                # Independent service read and write while the native menu
                # is visible and audio is still being delivered.
                rows=request("MP3QUERY 1 10 0 0 0","MP3QUERYRESULT",2)
                assert {int(row.split(",")[0]) for row in rows}=={first,second},rows
                favorite=cycle%2==0
                request(f"MP3EDIT 1 {first} 0 {int(favorite)}","MP3EDITRESULT")
                rows=request("MP3QUERY 1 10 0 2 0","MP3QUERYRESULT",int(favorite))
                if favorite: assert rows[0].startswith(f"{first},1,"),rows
                ok("PLUG mp3 LIBSCAN")
                wait("soak incremental scan",lambda:"2 unchanged; 0 incomplete sources" in ok("PLUG mp3 LIBSTATUS"))
                assert state()[0]==2,"playback ended before overlapping workload completed"
                assert capture()[0]>before_pcm,"PCM did not advance during OSD/catalog workload"
                key("Back","Music library","Artists")
                key("Back","MP3","Music library")
                ok("HITK Back",250)
                wait(f"cycle {cycle} end",lambda:command("PLUG mp3 CURR")[0]==550,90)
                assert capture()[:2]==(expected_bytes,expected_hash),(cycle,capture())
                with sqlite3.connect(work/"music.db") as db:
                    assert db.execute("SELECT id,path FROM tracks ORDER BY path").fetchall()==tracks
                snapshot=stats()
                snapshots.append(snapshot)
                print(f"NATIVE_MIXED_SOAK cycle={cycle+1} pcm_bytes={expected_bytes} "
                      f"rss_kib={snapshot['VmRSS']} threads={snapshot['Threads']} "
                      f"fds={snapshot['FDs']} elapsed_s={time.monotonic()-start_soak:.1f}",flush=True)
            # Restore test state for odd cycle counts, including the manual
            # run. Track IDs and the catalog must survive every rescan.
            request(f"MP3EDIT 1 {first} 0 0","MP3EDITRESULT")
            assert not request("MP3QUERY 1 10 0 2 0","MP3QUERYRESULT",0)
            flags,_=ok("PLUG mp3testoutput MP3EVENTS").split("|",1)
            assert flags=="1 1 1",flags
            final=stats()
            baseline=snapshots[0] # warmed first cycle, not process startup
            print(f"NATIVE_MIXED_SOAK=PASS cycles={args.soak_cycles} "
                  f"elapsed_s={time.monotonic()-start_soak:.1f} "
                  f"rss_kib={baseline['VmRSS']}->{final['VmRSS']} "
                  f"rss_peak_kib={max(s['VmRSS'] for s in snapshots)} "
                  f"threads={baseline['Threads']}->{final['Threads']} "
                  f"fds={baseline['FDs']}->{final['FDs']} "
                  f"osd_samples={len(key_ms)} osd_median_ms={statistics.median(key_ms):.1f} "
                  f"osd_max_ms={max(key_ms):.1f}",flush=True)
        elif args.mode=="decoder-stall":
            # Only arm after the real scan has completed: its metadata
            # probes must not accidentally consume the playback stall.
            with sqlite3.connect(work/"music.db") as db:
                first,second=[row[0] for row in db.execute("SELECT id FROM tracks ORDER BY path")]
            def submit(request,result,count):
                rid,status=map(int,ok("PLUG mp3testoutput "+request).split())
                assert rid>0 and status==0,(request,rid,status)
                wait(request,lambda:ok("PLUG mp3testoutput "+result).startswith(str(rid)+" "))
                fields=list(map(int,ok("PLUG mp3testoutput "+result).split("|",1)[0].split()))
                assert fields[:2]==[rid,0] and fields[-1]==count,(request,fields)
            def control(action,value=0):
                result=ok(f"PLUG mp3testoutput MP3CMD {action} {value}")
                assert result=="0",(action,value,result)
            def state():
                return list(map(int,ok("PLUG mp3testoutput MP3STATE").split("|",1)[0].split()))
            def arm_stall(path):
                decoder_entered.unlink(missing_ok=True)
                decoder_returned.unlink(missing_ok=True)
                fd=os.open(decoder_fifo,os.O_RDWR|os.O_NONBLOCK|os.O_CLOEXEC)
                path.touch(exist_ok=False)
                return fd
            def release_stall(fd,path):
                path.unlink(missing_ok=True)
                os.write(fd,b"R")
                os.close(fd)
            def catalog_query():
                submit("MP3QUERY 1 10 0 0 0","MP3QUERYRESULT",2)
            fd=arm_stall(read_arm)
            try:
                ok("PLUG mp3testoutput PCMCAPTURE 0")
                submit(f"MP3CATPLAY 1 {first} 0","MP3CATPLAYRESULT",1)
                wait("decoder read entered",decoder_entered.exists)
                assert capture()[0]==0,capture()
                start=time.monotonic()
                catalog_query()
                control(2)
                wait("paused with read stalled",lambda:state()[0]==3)
                print(f"NATIVE_DECODER_STALL query_pause_ms={(time.monotonic()-start)*1000:.1f}",flush=True)
                assert capture()[0]==0,capture()
                control(1)
                wait("resumed with read stalled",lambda:state()[0]==2)
                assert capture()[0]==0,capture()
            finally:
                release_stall(fd,read_arm)
            wait("PCM after decoder release",lambda:capture()[0]>10000)
            wait("decoder read recovery end",lambda:command("PLUG mp3 CURR")[0]==550,40)
            count,actual,_=capture()
            first_hash=14695981039346656037
            for byte in parts[0]:
                first_hash=((first_hash^byte)*1099511628211)&((1<<64)-1)
            assert count==output_counts[0]*4 and actual==first_hash,(count,actual,first_hash)
            print("NATIVE_DECODER_READ_STALL=PASS",flush=True)

            # A seek beyond the buffered data must not wait indefinitely
            # for an outstanding read or discard already decoded PCM.
            fd=arm_stall(seek_arm)
            try:
                ok("PLUG mp3testoutput PCMCAPTURE 0")
                submit(f"MP3CATPLAY 1 {first} 0","MP3CATPLAYRESULT",1)
                wait("later read held for seek",decoder_entered.exists)
                wait("PCM before stalled seek",lambda:capture()[0]>10000)
                before_clear=int(ok("PLUG mp3testoutput CLEARS"))
                before_events=ok("PLUG mp3testoutput MP3EVENTS").split("|",1)[1]
                start=time.monotonic()
                control(6,-1)
                control(2)
                wait("pause following rejected seek",lambda:state()[0]==3)
                assert not decoder_returned.exists()
                assert int(ok("PLUG mp3testoutput CLEARS"))==before_clear
                after_events=ok("PLUG mp3testoutput MP3EVENTS").split("|",1)[1]
                def seeks(raw):
                    return [row for row in raw.split(";") if row.startswith("4,")]
                assert seeks(before_events)==seeks(after_events),(before_events,after_events)
                print(f"NATIVE_DECODER_SEEK_STALL pause_ms={(time.monotonic()-start)*1000:.1f}",flush=True)
                control(1)
                wait("resumed after rejected seek",lambda:state()[0]==2)
            finally:
                release_stall(fd,seek_arm)
            wait("stalled seek recovery end",lambda:command("PLUG mp3 CURR")[0]==550,40)
            assert capture()[:2]==(output_counts[0]*4,first_hash),capture()
            print("NATIVE_DECODER_SEEK_STALL=PASS",flush=True)

            # The speculative next-track open is independent of the
            # currently decoding track. Stop invalidates that speculation,
            # without waiting for the held open or destroying its resource.
            fd=arm_stall(open_arm)
            try:
                ok("PLUG mp3testoutput DELAY 30")
                ok("PLUG mp3testoutput PCMCAPTURE 0")
                submit(f"MP3ALBUM {audio}","MP3CATPLAYRESULT",2)
                wait("prefetch open entered",decoder_entered.exists)
                wait("PCM with prefetch held",lambda:capture()[0]>10000)
                start=time.monotonic()
                control(3)
                wait("stop with prefetch held",lambda:state()[0]==0)
                print(f"NATIVE_PREFETCH_STALL stop_ms={(time.monotonic()-start)*1000:.1f}",flush=True)
                assert capture()[0]<=output_counts[0]*4,capture()
                catalog_query()
            finally:
                release_stall(fd,open_arm)
            # Superseded speculative data must not leak into a new queue.
            ok("PLUG mp3testoutput DELAY 5")
            ok("PLUG mp3testoutput PCMCAPTURE 0")
            submit(f"MP3CATPLAY 1 {first} 0","MP3CATPLAYRESULT",1)
            wait("replacement PCM",lambda:capture()[0]>10000)
            wait("replacement end",lambda:command("PLUG mp3 CURR")[0]==550,40)
            assert capture()[:2]==(output_counts[0]*4,first_hash),capture()
            print("NATIVE_PREFETCH_OPEN_STALL=PASS",flush=True)

            # A short lifecycle soak, not an hours-long memory benchmark.
            # Alternate complete single-track playback with explicit stop
            # and subsequent replay, while querying the local catalog.
            def proc_stats():
                fields={}
                for line in Path(f"/proc/{process.pid}/status").read_text().splitlines():
                    if line.startswith(("VmRSS:","Threads:")):
                        key,value=line.split(":",1)
                        fields[key]=int(value.split()[0])
                assert set(fields)=={"VmRSS","Threads"},fields
                return fields
            hashes=[]
            for part in parts:
                digest=14695981039346656037
                for byte in part:
                    digest=((digest^byte)*1099511628211)&((1<<64)-1)
                hashes.append(digest)
            before=proc_stats()
            start_soak=time.monotonic()
            for cycle in range(8):
                index=cycle%2
                track=(first,second)[index]
                ok(f"PLUG mp3testoutput DELAY {30 if cycle%4==0 else 5}")
                ok("PLUG mp3testoutput PCMCAPTURE 0")
                submit(f"MP3CATPLAY 1 {track} 0","MP3CATPLAYRESULT",1)
                wait(f"soak {cycle} PCM",lambda:capture()[0]>10000)
                if cycle%4==0:
                    # Keep the short fixture active across the asynchronous
                    # query, rather than racing its natural end of playback.
                    control(2)
                    wait(f"soak {cycle} pause",lambda:state()[0]==3)
                    paused=capture()[0]
                    catalog_query()
                    assert capture()[0]==paused,(cycle,capture(),paused)
                    control(3)
                    wait(f"soak {cycle} stop",lambda:state()[0]==0)
                    wait(f"soak {cycle} inactive",lambda:command("PLUG mp3 CURR")[0]==550)
                    assert 0<capture()[0]<output_counts[index]*4,capture()
                else:
                    catalog_query()
                    wait(f"soak {cycle} end",lambda:command("PLUG mp3 CURR")[0]==550,40)
                    assert capture()[:2]==(output_counts[index]*4,hashes[index]),(cycle,capture())
            after=proc_stats()
            print(f"NATIVE_DECODER_LIFECYCLE_SOAK=PASS cycles=8 "
                  f"rss_kib={before['VmRSS']}->{after['VmRSS']} "
                  f"threads={before['Threads']}->{after['Threads']} "
                  f"elapsed_ms={(time.monotonic()-start_soak)*1000:.1f}",flush=True)

            # Shutdown while a decoder read is outstanding. Hold beyond
            # the former three-second forced cancellation deadline. The
            # actual libsndfile read must return before resources are freed.
            # This is a controlled finite stall, not a shutdown deadline.
            fd=arm_stall(read_arm)
            try:
                submit(f"MP3CATPLAY 1 {second} 0","MP3CATPLAYRESULT",1)
                wait("shutdown read entered",decoder_entered.exists)
                start=time.monotonic()
                process.terminate()
                time.sleep(4.5)
                assert process.poll() is None,"VDR exited while read was held"
                assert not decoder_returned.exists(),"held libsndfile read returned early"
            finally:
                release_stall(fd,read_arm)
            assert process.wait(timeout=20)==0,process.returncode
            assert decoder_returned.exists(),"held libsndfile read was cancelled instead of returning"
            print(f"NATIVE_DECODER_SHUTDOWN_RELEASE=PASS elapsed_ms={(time.monotonic()-start)*1000:.1f}",flush=True)
        elif args.mode=="large-osd":
            # Only test metadata navigation. The synthetic entries are
            # never played and exist solely in this disposable database.
            with sqlite3.connect(work/"music.db") as db:
                db.executemany(
                    "INSERT INTO tracks(source,path,title,artist,album,album_artist,genre,disc,track,year,duration_ms,size,mtime) "
                    "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?)",
                    (("synthetic",f"{i:06d}.flac",f"Synthetic {i:06d}","AAA artist","AAA album","AAA artist",
                      "Test",1,i+1,2026,1000,0,0) for i in range(100000)))
                assert db.execute("SELECT count(*) FROM tracks").fetchone()[0]==100002
            def rss_kib():
                for line in Path(f"/proc/{process.pid}/status").read_text().splitlines():
                    if line.startswith("VmRSS:"): return int(line.split()[1])
                raise AssertionError("VmRSS missing")
            timing_mode="baseline" if args.osd_baseline else "fast"
            trace_count=0
            def timing_rows():
                return [line.split()[1:] for line in log_path.read_text(errors="replace").splitlines()
                        if line.startswith("MP3_OSD_TIMING ")]
            def observed_key(key,title,selected,label):
                global trace_count
                start=time.monotonic_ns()
                ok("HITK "+key,250)
                wait(label,lambda:osd(title,selected))
                observed=time.monotonic_ns()
                print(f"NATIVE_OSD_PERF {label} mode={timing_mode} observed_ms={(observed-start)/1e6:.1f}",flush=True)
                if selected.startswith("Synthetic "):
                    wait(label+" timing",lambda:len(timing_rows())>trace_count)
                    traces=timing_rows()
                    assert len(traces)==trace_count+1,traces
                    trace_count+=1
                    request,entered,submitted,worker_start,sql_end,published,received,displayed=map(int,traces[-1])
                    stamps=[start,entered,submitted,worker_start,sql_end,published,received,displayed]
                    assert request>0 and stamps==sorted(stamps) and min(stamps)>0,(label,stamps)
                    stages=("key_to_plugin","plugin_to_submit","submit_to_worker","worker_sql","publish","dispatch","menu_display")
                    detail=" ".join(f"{stage}_ms={(b-a)/1e6:.3f}" for stage,a,b in zip(stages,stamps,stamps[1:]))
                    print(f"NATIVE_OSD_STAGES {label} mode={timing_mode} id={request} {detail} total_ms={(displayed-start)/1e6:.3f}",flush=True)
            ok("PLUG mp3 MAIN",250)
            wait("root",lambda:osd("MP3","Music library"))
            observed_key("Ok","Music library","Artists","library_home")
            ok("HITK Down",250); ok("HITK Down",250); ok("HITK Down",250)
            wait("all tracks selection",lambda:osd("Music library","All tracks"))
            before_rss=rss_kib()
            observed_key("Ok","All tracks","Synthetic 000000","first_page_100k")
            for page in range(1,6):
                observed_key("Green","All tracks",f"Synthetic {page*100:06d}",f"page_{page+1}_100k")
            for page in range(4,-1,-1):
                observed_key("Red","All tracks",f"Synthetic {page*100:06d}",f"return_page_{page+1}_100k")
            print(f"NATIVE_OSD_PERF rss_before_kib={before_rss} rss_after_kib={rss_kib()}",flush=True)
            observed_key("Back","Music library","Artists","back_home")
            ok("HITK Down",250); ok("HITK Down",250); ok("HITK Down",250)
            wait("locked test selection",lambda:osd("Music library","All tracks"))
            # The owner thread must remain responsive while SQLite cannot
            # serve a worker's read, and old results must not replace Home.
            with sqlite3.connect(work/"music.db",timeout=5) as locked:
                locked.execute("BEGIN EXCLUSIVE")
                observed_key("Ok","All tracks","","locked_catalog_open")
                observed_key("Back","Music library","Artists","locked_catalog_back")
                locked.rollback()
            ok("HITK Down",250); ok("HITK Down",250); ok("HITK Down",250)
            wait("recovery selection",lambda:osd("Music library","All tracks"))
            observed_key("Ok","All tracks","Synthetic 000000","recovered_page")
            print("NATIVE_OSD_100K=PASS",flush=True)
        elif args.mode=="services":
            assert int(ok("PLUG mp3testoutput MP3CAP")) & 65535 == 65535
            for check in range(1,9):
                assert ok(f"PLUG mp3testoutput MP3SERVICECHECK {check}")=="PASS",check
            print("native service ABI validation and wrong-thread rejection passed",flush=True)
            def async_request(command,result_command,expected_count=None):
                request,status=map(int,ok("PLUG mp3testoutput "+command).split())
                assert request>0 and status==0,(request,status,command)
                def completed():
                    return ok("PLUG mp3testoutput "+result_command).startswith(str(request)+" ")
                wait("async "+command,completed)
                result=ok("PLUG mp3testoutput "+result_command)
                header,*rows=result.split("|")
                values=list(map(int,header.split()))
                assert values[:2]==[request,0],result
                if expected_count is not None: assert values[-1]==expected_count,result
                return values,rows
            def query(kind,limit=128,offset=0,flags=0,playlist=0,search=""):
                return async_request(f"MP3QUERY {kind} {limit} {offset} {flags} {playlist} {search}","MP3QUERYRESULT")
            def edit(kind,track=0,playlist=0,favorite=0,name=""):
                return async_request(f"MP3EDIT {kind} {track} {playlist} {favorite} {name}","MP3EDITRESULT")
            def contention_batch(locked=False):
                before=list(map(int,ok("PLUG mp3testoutput MP3COMPLETIONS").split()))
                ids=list(map(int,ok("PLUG mp3testoutput MP3BATCH").split()))
                assert len(ids)==4 and min(ids)>0,ids
                results=("MP3QUERYRESULT","MP3CATPLAYRESULT","MP3EDITRESULT","MP3ARTRESULT")
                for i,(request,result_command) in enumerate(zip(ids,results)):
                    wait("contended "+result_command,lambda:ok("PLUG mp3testoutput "+result_command).startswith(str(request)+" "))
                    result=ok("PLUG mp3testoutput "+result_command)
                    values=list(map(int,result.split("|",1)[0].split()))
                    assert values[:2]==[request,0 if i==0 and not locked else 5],result
                    if i==0: assert values[-1]==(0 if locked else 1),result
                    if i==1: assert values[-1]==0,result
                    if i==3: assert values[2:]==[0,0,0],result
                after=list(map(int,ok("PLUG mp3testoutput MP3COMPLETIONS").split()))
                assert after==[n+1 for n in before],(before,after)
                print(f"NATIVE_SERVICE_CONTENTION locked={locked} ids={ids} completions={after} PASS",flush=True)
                return ids
            first_batch=contention_batch()
            # Hold a local SQLite exclusive lock until all failure events arrive.
            # This tests completion semantics, not a network filesystem outage.
            with sqlite3.connect(work/"music.db",timeout=5) as locked_db:
                locked_db.execute("BEGIN EXCLUSIVE")
                second_batch=contention_batch(locked=True)
                locked_db.rollback()
            assert all(new>old for old,new in zip(first_batch,second_batch)),(first_batch,second_batch)
            values,rows=query(1,1,search="Part")
            assert values[-1]==1 and values[2]&16, (values,rows)
            first=int(rows[0].split(",")[0])
            values,rows=query(1,1,1,search="Part")
            second=int(rows[0].split(",")[0])
            assert first>0 and second>0 and first!=second and not values[2]&16
            for track_id,number in ((first,1),(second,2)):
                exact,track_rows=query(6,1,playlist=track_id)
                assert exact[-1]==1 and exact[2]&256 and not exact[2]&16,(exact,track_rows)
                fields=track_rows[0].split(",")
                assert int(fields[0])==track_id and fields[-2:]==[str(audio.resolve()),f"part{number}.flac"],fields
            assert query(6,1,playlist=9223372036854775807)[0][-1]==0
            print("native exact track source resolution passed",flush=True)
            assert query(2)[0][-1]==1
            assert query(3)[0][-1]==1
            values,rows=async_request("MP3QUERYARTIST 3 128 0 0 0 CI","MP3QUERYRESULT",1)
            assert rows[0].split(",",3)[2:]==["2","Continuous"],rows
            assert int(rows[0].split(",")[0])==0,rows
            values,rows=async_request("MP3QUERYARTIST 3 128 0 64 0 CI","MP3QUERYRESULT",1)
            assert values[2]&64 and int(rows[0].split(",")[0])==first,(values,rows)
            assert rows[0].split(",",3)[2:]==["2","Continuous"],rows
            print("native opt-in album artwork track identity passed",flush=True)
            async_request("MP3QUERYARTIST 3 128 0 0 0 No such artist","MP3QUERYRESULT",0)
            print("native artist-filtered albums and complete album track count passed",flush=True)
            assert query(4)[0][-1]==0
            missing,_=async_request(f"MP3ART {first}","MP3ARTRESULT")
            assert missing[2:]==[0,0,0],missing
            if args.cached_enriched_cover:
                assert not assignment_db.exists(), "artwork reader created assignment database"
                assert ok("PLUG mp3 LIBIDENTSTATUS").startswith("idle:")
                with sqlite3.connect(work/"music.db") as db:
                    tracks=db.execute("SELECT source,path,title,artist,album,album_artist,disc,track,year,duration_ms,fingerprint FROM tracks ORDER BY path").fetchall()
                assert len(tracks)==2 and all(t[6]==1 and t[10] for t in tracks),tracks
                def field(value):
                    value=str(value)
                    return f"{len(value.encode('utf-8'))}:{value}"
                source,_,_,artist,album,album_artist,*_=tracks[0]
                effective=album_artist or artist
                evidence="scan-v1:"+"".join(field(t[1])+field(t[10]) for t in tracks)
                year=next((t[8] for t in tracks if t[8]>0),0)
                signature="v1:"+"".join(map(field,(album,effective,"",year,1,len(tracks),evidence)))
                for t in sorted(tracks,key=lambda t:(t[6],t[7],t[2],t[3],t[9])):
                    signature+="".join(map(field,(t[6],t[7],t[2],t[3],t[9])))
                with sqlite3.connect(assignment_db) as db:
                    db.execute(f"PRAGMA application_id={0x4d503345}")
                    db.execute("PRAGMA user_version=1")
                    db.execute("CREATE TABLE album_assignment_v1(source TEXT NOT NULL,artist TEXT NOT NULL,album TEXT NOT NULL,evidence TEXT NOT NULL,mbid TEXT NOT NULL,kind INTEGER NOT NULL,score INTEGER NOT NULL,updated INTEGER NOT NULL,PRIMARY KEY(source,artist,album)) WITHOUT ROWID")
                    db.execute("INSERT INTO album_assignment_v1 VALUES(?,?,?,?,?,?,?,?)",(source,effective,album,signature,"76df3287-6cda-33eb-8e9a-044b5e15ffdd",1,90,int(time.time())))
                ok(f"PLUG mp3 LIBIDENTIFY {first}")
                wait("cached identification",lambda:ok("PLUG mp3 LIBIDENTSTATUS").startswith("complete: cached "))
                matched,_=async_request(f"MP3ART {first}","MP3ARTRESULT")
                assert matched[2]>24 and matched[3]==512 and 0<matched[4]<=512,matched
                with sqlite3.connect(assignment_db) as db:
                    db.execute("UPDATE album_assignment_v1 SET evidence='stale'")
                stale,_=async_request(f"MP3ART {first}","MP3ARTRESULT")
                assert stale[2:]==[0,0,0],stale
                with sqlite3.connect(assignment_db) as db:
                    db.execute("UPDATE album_assignment_v1 SET evidence=?",(signature,))
                print("NATIVE_ENRICHED_COVER_CACHE=PASS",flush=True)
                # Open the optional native online album menu and start the
                # same cached identification through actual VDR remote keys.
                ok("PLUG mp3 MAIN",250)
                wait("online root",lambda:osd("MP3","Music library"))
                ok("HITK Ok",250)
                wait("online library",lambda:osd("Music library","Artists"))
                for _ in range(3): ok("HITK Down",250)
                wait("online all tracks selection",lambda:osd("Music library","All tracks"))
                ok("HITK Ok",250)
                wait("online track list",lambda:osd("All tracks","Part 1"))
                # Select a different track of the same album: the previous
                # track's completion must not satisfy this new OSD request.
                ok("HITK Down",250)
                wait("second track",lambda:osd("All tracks","Part 2"))
                ok("HITK Ok",250)
                wait("online track detail",lambda:osd("Track details","Part 2"))
                ok("HITK 0",250)
                wait("fresh online album menu",lambda:osd("Online album information","Identify this album online"))
                ok("HITK Red",250)
                wait("online menu completion",lambda:osd("Online album information","Album identification complete")
                     and ok("PLUG mp3 LIBIDENTSTATUS")=="complete: cached "+ORIGINAL)
                assert not brainz_fixture.requests,brainz_fixture.requests
                print("NATIVE_ONLINE_ALBUM_OSD=PASS",flush=True)
                # Explicit review must preserve the existing assignment until
                # a real remote-control selection and confirmation are made.
                ok("HITK Green",250)
                wait("ambiguous editions",lambda:ok("PLUG mp3 LIBIDENTSTATUS")==
                     "complete: ambiguous; manual selection required")
                wait("review displayed",lambda:osd("Online album information","Album identification complete")
                     and ALTERNATIVE in ok("PLUG mp3testoutput OSDROWS"))
                assert brainz_fixture.requests==["search",ORIGINAL,ALTERNATIVE],brainz_fixture.requests
                with sqlite3.connect(assignment_db) as db:
                    assert db.execute("SELECT mbid FROM album_assignment_v1").fetchone()==(ORIGINAL,)
                ok("HITK Down",250)
                wait("first edition",lambda:osd("Online album information",ORIGINAL))
                ok("HITK Down",250)
                wait("alternative edition",lambda:osd("Online album information",ALTERNATIVE))
                ok("HITK Ok",250)
                wait("release confirmation prompt",lambda:"Use this MusicBrainz release?" in
                     ok("PLUG mp3testoutput OSDMESSAGE"))
                ok("HITK Back",250)
                wait("release confirmation dismissed",lambda:"Use this MusicBrainz release?" not in
                     ok("PLUG mp3testoutput OSDMESSAGE"))
                with sqlite3.connect(assignment_db) as db:
                    assert db.execute("SELECT mbid FROM album_assignment_v1").fetchone()==(ORIGINAL,)
                ok("HITK Ok",250)
                wait("release confirmation reopened",lambda:"Use this MusicBrainz release?" in
                     ok("PLUG mp3testoutput OSDMESSAGE"))
                ok("HITK Ok",250)
                wait("manual confirmation",lambda:ok("PLUG mp3 LIBIDENTSTATUS")==
                     "complete: manual "+ALTERNATIVE)
                with sqlite3.connect(assignment_db) as db:
                    assert db.execute("SELECT mbid,kind FROM album_assignment_v1").fetchone()==(ALTERNATIVE,2)
                for _ in range(5): ok("HITK Back",250)
                corrected,_=async_request(f"MP3ART {first}","MP3ARTRESULT")
                assert corrected[2]>24 and corrected[3]==512 and corrected[4]<matched[4],(matched,corrected)
                ok(f"PLUG mp3 LIBIDENTIFY {first}")
                wait("manual choice retained",lambda:ok("PLUG mp3 LIBIDENTSTATUS")=="complete: cached "+ALTERNATIVE)
                assert brainz_fixture.requests==["search",ORIGINAL,ALTERNATIVE],brainz_fixture.requests
                assert not brainz_fixture.errors,brainz_fixture.errors
                print("NATIVE_ONLINE_MANUAL_SELECTION=PASS",flush=True)
                # Hold an actual TLS response while a review is in flight.
                # Disabling online must invalidate its OSD revision, preserve
                # the manual assignment and prevent new provider operations.
                ok("PLUG mp3 MAIN",250)
                wait("cancel root",lambda:osd("MP3","Music library"))
                ok("HITK Ok",250)
                wait("cancel library",lambda:osd("Music library","Artists"))
                for _ in range(3): ok("HITK Down",250)
                wait("cancel all tracks",lambda:osd("Music library","All tracks"))
                ok("HITK Ok",250)
                wait("cancel tracks",lambda:osd("All tracks","Part 1"))
                ok("HITK Ok",250)
                wait("cancel detail",lambda:osd("Track details","Part 1"))
                ok("HITK 0",250)
                wait("cancel online menu",lambda:osd("Online album information","Album identification complete"))
                brainz_fixture.hold.set()
                ok("HITK Green",250)
                wait("provider entered",brainz_fixture.entered.is_set)
                wait("review running",lambda:osd("Online album information","Album identification running"))
                assert ok("PLUG mp3 LIBONLINE OFF")=="disabled"
                assert command(f"PLUG mp3 LIBIDENTIFY {first}")[0]==550
                brainz_fixture.release.set()
                assert ok("PLUG mp3 LIBONLINE ON")=="enabled"
                wait("invalidated review cancelled",lambda:ok("PLUG mp3 LIBIDENTSTATUS").startswith("cancelled:"))
                wait("invalidated OSD",lambda:osd("Online album information","Identify this album online"))
                assert ALTERNATIVE not in ok("PLUG mp3testoutput OSDROWS")
                with sqlite3.connect(assignment_db) as db:
                    assert db.execute("SELECT mbid,kind FROM album_assignment_v1").fetchone()==(ALTERNATIVE,2)
                assert brainz_fixture.requests==["search",ORIGINAL,ALTERNATIVE,"search"],brainz_fixture.requests
                for _ in range(5): ok("HITK Back",250)
                print("NATIVE_ONLINE_CANCEL_DISABLE=PASS",flush=True)
            if args.cached_online_cover:
                cached,_=async_request(f"MP3ART {second}","MP3ARTRESULT")
                assert cached[2]>24 and cached[3]==512 and 0<cached[4]<=512,cached
                local=audio/"part2.png"
                subprocess.run(["ffmpeg","-nostdin","-hide_banner","-loglevel","error",
                                "-f","lavfi","-i","color=c=red:s=64x96","-frames:v","1",
                                "-threads","1",str(local)],check=True)
                try:
                    preferred,_=async_request(f"MP3ART {second}","MP3ARTRESULT")
                    assert preferred[2]>24 and preferred[4]==512 and 0<preferred[3]<512,preferred
                finally:
                    local.unlink()
                print("NATIVE_ENRICHED_LOCAL_PRIORITY=PASS" if args.cached_enriched_cover else "NATIVE_ONLINE_COVER_CACHE=PASS",flush=True)
                if args.cached_enriched_cover:
                    assert ok("PLUG mp3 LIBONLINE")=="enabled"
                    assert ok("PLUG mp3 LIBONLINE OFF")=="disabled"
                    assert command(f"PLUG mp3 LIBIDENTIFY {first}")[0]==550
                    assert command(f"PLUG mp3 LIBIDENTREFRESH {first}")[0]==550
                    disabled,_=async_request(f"MP3ART {first}","MP3ARTRESULT")
                    assert disabled[2:]==[0,0,0],disabled
                    assert ok("PLUG mp3 LIBONLINE ON")=="enabled"
                    enabled,_=async_request(f"MP3ART {first}","MP3ARTRESULT")
                    assert enabled[2]>24,enabled
                    # Exercise the real VDR setup menu, not just the
                    # equivalent SVDRP commands. Follow observed selections.
                    def choose_item(title,fragment):
                        for _ in range(35):
                            wait("setup menu "+title,lambda:osd(title) and
                                 bool(ok("PLUG mp3testoutput OSD").split("|",1)[1]))
                            current=ok("PLUG mp3testoutput OSD")
                            if fragment in current.split("|",1)[1]: return
                            ok("HITK Down",250)
                            wait("setup selection after "+current,lambda:ok("PLUG mp3testoutput OSD")!=current,3)
                        raise AssertionError("setup item not found: "+fragment)
                    # The package matrix also runs against yaVDR VDR 2.8.3.
                    # Derive the exact setup title from the tested executable,
                    # rather than accepting a generic or hard-coded OSD title.
                    version_line=subprocess.check_output(
                        [str(vdr/"vdr"),"--version"],text=True,
                        env={**os.environ,"LC_ALL":"C.UTF-8"}).splitlines()[0]
                    import re
                    version_match=re.match(r"^vdr \(([0-9]+\.[0-9]+\.[0-9]+)(?:/[^)]+)?\)",version_line)
                    assert version_match,version_line
                    setup_title="Setup - VDR "+version_match.group(1)
                    print("NATIVE_SETUP_TITLE="+setup_title,flush=True)
                    def open_native_setup():
                        ok("HITK Menu",250)
                        choose_item("VDR","Setup")
                        ok("HITK Ok",250)
                        choose_item(setup_title,"Plugins")
                        ok("HITK Ok",250)
                        choose_item("Setup - Plugins","mp3 (")
                        ok("HITK Ok",250)
                        choose_item("Setup - Plugin 'mp3'","Online services ...")
                        ok("HITK Ok",250)
                        choose_item("Online services","Online music services")
                    wait("menu closed before setup",lambda:ok("PLUG mp3testoutput OSD").startswith("|"))
                    open_native_setup()
                    ok("HITK Left",250)
                    wait("native toggle off",lambda:osd("Online services","no"))
                    ok("HITK Ok",250)
                    wait("native setup saved",lambda:ok("PLUG mp3 LIBONLINE")=="disabled"
                         and osd("Setup - Plugin 'mp3'","Online services ..."))
                    for _ in range(4): ok("HITK Back",250)
                    wait("setup closed",lambda:ok("PLUG mp3testoutput OSD").startswith("|"))
                    open_native_setup()
                    ok("HITK Yellow",250)
                    wait("native cache status",lambda:"Cover cache maintenance idle" in
                         ok("PLUG mp3testoutput OSDMESSAGE"))
                    ok("HITK Blue",250)
                    wait("native cache confirmation",lambda:"Clear downloaded online covers?" in
                         ok("PLUG mp3testoutput OSDMESSAGE"))
                    ok("HITK Back",250)
                    wait("native cache clear declined",lambda:"Clear downloaded online covers?" not in
                         ok("PLUG mp3testoutput OSDMESSAGE"))
                    with sqlite3.connect(cover_cache) as db:
                        assert db.execute("SELECT count(*) FROM caa_front500_v1").fetchone()[0]==2
                    # Keep both cached entries through the actual process
                    # restart; the destructive confirmation is exercised there.
                    for _ in range(5): ok("HITK Back",250)
                    wait("native setup closed",lambda:ok("PLUG mp3testoutput OSD").startswith("|"))
                    print("NATIVE_ONLINE_SETUP_OSD=PASS",flush=True)
                    with sqlite3.connect(assignment_db) as db:
                        assert db.execute("SELECT count(*) FROM album_assignment_v1").fetchone()[0]==1
                    print("NATIVE_ONLINE_RUNTIME_CONTROL=PASS",flush=True)
            subprocess.run(["ffmpeg","-nostdin","-hide_banner","-loglevel","error",
                            "-f","lavfi","-i","color=c=green:s=64x96","-frames:v","1",
                            "-threads","1",str(audio/"part1.png")],check=True)
            art,_=async_request(f"MP3ART {first}","MP3ARTRESULT")
            assert art[2]>24 and 0<art[3]<=512 and 0<art[4]<=512,art
            edit(1,track=first,favorite=1)
            values,rows=query(1,flags=2)
            assert values[-1]==1 and rows[0].startswith(str(first)+",1,")
            edit(2,name="Service playlist")
            edit(3,track=first,name="Service playlist")
            edit(3,track=second,name="Service playlist")
            values,rows=query(5)
            playlist=int(rows[0].split(",")[0])
            assert playlist>0 and values[-1]==1
            assert query(1,playlist=playlist)[0][-1]==2
            edit(8,track=first,playlist=playlist)
            values,rows=query(1,playlist=playlist)
            assert [int(row.split(",")[0]) for row in rows]==[second,first]
            # A named playlist is played via catalog identity, no OSD opened.
            async_request(f"MP3CATPLAY 3 {playlist} 0","MP3CATPLAYRESULT",2)
            wait("service audio",lambda:capture()[0]>10000)
            wait("service end",lambda:command("PLUG mp3 CURR")[0]==550)
            assert capture()[0]==expected_bytes,capture()
            edit(4,track=first,playlist=playlist)
            assert query(1,playlist=playlist)[0][-1]==1
            edit(5,playlist=playlist,name="Renamed playlist")
            assert query(5)[1][0].endswith(",Renamed playlist")
            edit(6,playlist=playlist)
            assert query(5)[0][-1]==0
            edit(1,track=first)
            assert query(1,flags=2)[0][-1]==0
            ok("PLUG mp3testoutput PCMCAPTURE 0")
            async_request(f"MP3CATPLAY 1 {first} 0","MP3CATPLAYRESULT",1)
            wait("single track PCM",lambda:capture()[0]>10000)
            wait("single track end",lambda:command("PLUG mp3 CURR")[0]==550)
            assert capture()[0]==output_counts[0]*4
            # Resolve the opaque identity returned by the real provider.
            # The legacy native source-path playback remains exercised by
            # the other native album/soak fixtures.
            album_header,album_rows=query(3,flags=128)
            assert album_header[2]&128 and len(album_rows)==1,album_rows
            alias=album_rows[0].rsplit(",",1)[1]
            assert len(alias)==32 and all(c in "0123456789abcdef" for c in alias),alias
            ok("PLUG mp3testoutput PCMCAPTURE 0")
            async_request(f"MP3ALBUMALIAS {alias}","MP3CATPLAYRESULT",2)
            wait("album PCM",lambda:capture()[0]>10000)
            wait("album end",lambda:command("PLUG mp3 CURR")[0]==550)
            assert capture()[0]==expected_bytes,capture()
            ok("PLUG mp3testoutput DELAY 20")
            ok("PLUG mp3testoutput PCMCAPTURE 0")
            async_request(f"MP3CATPLAY 1 {first} 0","MP3CATPLAYRESULT",1)
            wait("append first PCM",lambda:capture()[0]>10000)
            assert ok("PLUG mp3testoutput MP3CMD 2 0")=="0"
            def playback_fields():
                return list(map(int,ok("PLUG mp3testoutput MP3STATE").split("|",1)[0].split()))
            wait("append paused",lambda:playback_fields()[0]==3)
            async_request(f"MP3CATPLAY 1 {second} 1","MP3CATPLAYRESULT",1)
            wait("append retained paused queue",lambda:playback_fields()[0]==3 and playback_fields()[3]==2)
            def queue_page(offset,limit):
                header,*rows=ok(f"PLUG mp3testoutput MP3QUEUE {offset} {limit}").split("|")
                return list(map(int,header.split())),rows
            q0,rows0=queue_page(0,1)
            q1,rows1=queue_page(1,1)
            assert q0[0]==q1[0]==0 and q0[1]==q1[1]>0,(q0,q1,rows0,rows1)
            assert q0[2:]==q1[2:]==[1,2,1],(q0,q1)
            assert rows0[0].split(",",2)[:2]==["1",str(first)],rows0
            assert rows1[0].split(",",2)[:2]==["2",str(second)],rows1
            assert queue_page(2,1)[0][-1]==0
            assert queue_page(0,13)[0][0]==2
            print("native paged queue readback and stable revision passed",flush=True)
            def lyric_page(track,offset,limit):
                header,*rows=ok(f"PLUG mp3testoutput MP3LYRICS {track} {offset} {limit}").split("|")
                return list(map(int,header.split())),rows
            assert lyric_page(second,0,1)[0][1]==0
            wait("current lyrics ready",lambda:lyric_page(first,0,1)[0][1]==2)
            l0,lines0=lyric_page(first,0,1)
            l1,lines1=lyric_page(first,1,1)
            assert l0[:3]==l1[:3]==[0,2,2] and l0[3]==l1[3]>0
            assert l0[4:]==l1[4:]==[2,1]
            assert lines0==["0,First fixture"] and lines1==["1000,Second fixture"]
            print("native on-demand timed lyrics without OSD passed",flush=True)
            assert ok("PLUG mp3testoutput MP3CMD 1 0")=="0"
            wait("append end",lambda:command("PLUG mp3 CURR")[0]==550,40)
            assert capture()[0]==expected_bytes,capture()
            print("native exact album playback and append to paused queue passed",flush=True)
            if args.io_stall_shim:
                # The FIFO read is deliberately blocked in a scanner syscall
                # wrapper. This is not a real NFS mount or an uninterruptible
                # kernel sleep. Release in finally, even when an assertion fails.
                release_fd=os.open(fifo,os.O_RDWR|os.O_NONBLOCK|os.O_CLOEXEC)
                try:
                    arm.touch(exist_ok=False)
                    ok("PLUG mp3 LIBSCAN FULL")
                    wait("scanner entered blocking syscall",entered.exists)
                    assert ok("PLUG mp3 LIBSTATUS").startswith("running:")
                    assert command("PLUG mp3 LIBSCAN")[0]==550
                    start=time.monotonic()
                    assert query(1)[0][-1]==2
                    ok("PLUG mp3 MAIN",250)
                    wait("blocked scan root",lambda:osd("MP3","Music library"))
                    ok("HITK Ok",250)
                    wait("blocked scan library",lambda:osd("Music library","Artists"))
                    ok("HITK Back",250)
                    wait("blocked scan root restored",lambda:osd("MP3","Music library"))
                    ok("HITK Back",250)
                    print(f"NATIVE_SCAN_STALL navigation_and_query_ms={(time.monotonic()-start)*1000:.1f}",flush=True)
                    ok("PLUG mp3testoutput PCMCAPTURE 0")
                    async_request(f"MP3CATPLAY 1 {first} 0","MP3CATPLAYRESULT",1)
                    wait("PCM while scanner blocked",lambda:capture()[0]>10000)
                    assert ok("PLUG mp3testoutput MP3CMD 3 0")=="0"
                    wait("stop while scanner blocked",lambda:playback_fields()[0]==0)
                    start=time.monotonic()
                    assert ok("PLUG mp3 LIBCANCEL")=="Cancellation requested"
                    assert ok("PLUG mp3 LIBSTATUS").startswith("running:")
                    print(f"NATIVE_SCAN_STALL cancel_request_and_status_ms={(time.monotonic()-start)*1000:.1f}",flush=True)
                finally:
                    arm.unlink(missing_ok=True)
                    os.write(release_fd,b"R")
                    os.close(release_fd)
                wait("cancel after syscall release",lambda:ok("PLUG mp3 LIBSTATUS").startswith("cancelled:"))
                ok("PLUG mp3 LIBSCAN")
                wait("scan after release",lambda:"2 unchanged; 0 incomplete sources" in ok("PLUG mp3 LIBSTATUS"))
                assert query(1)[0][-1]==2
                print("NATIVE_SCAN_STALL=PASS",flush=True)
            # Simulate a vanished source (not a real NFS/CIFS hang).
            # The catalog is local and must stay readable, even after a failed
            # scan. Restore the directory to prove recovery without reimport.
            edit(1,track=first,favorite=1)
            missing_source=work/"audio-unavailable"
            audio.rename(missing_source)
            try:
                assert ok("PLUG mp3testoutput MP3SCAN 1")=="0"
                def scan_failed():
                    return "1 incomplete sources" in ok("PLUG mp3 LIBSTATUS")
                wait("unavailable source scan",scan_failed)
                assert query(1)[0][-1]==2
                values,rows=query(1,flags=2)
                assert values[-1]==1 and rows[0].startswith(str(first)+",1,")
                # No PCM must be output for a missing file. Playback service
                # acceptance is queue admission, not successful decoding.
                ok("PLUG mp3testoutput PCMCAPTURE 0")
                before_sequence=playback_fields()[7]
                async_request(f"MP3CATPLAY 1 {first} 0","MP3CATPLAYRESULT",1)
                def missing_finished():
                    fields=playback_fields()
                    return fields[7]>before_sequence and fields[0]==0 and command("PLUG mp3 CURR")[0]==550
                wait("missing track stops",missing_finished)
                assert capture()[0]==0
            finally:
                missing_source.rename(audio)
            assert ok("PLUG mp3testoutput MP3SCAN 1")=="0"
            wait("restored source scan",lambda:"2 unchanged; 0 incomplete sources" in ok("PLUG mp3 LIBSTATUS"))
            assert query(1,flags=2)[0][-1]==1
            ok("PLUG mp3testoutput PCMCAPTURE 0")
            async_request(f"MP3CATPLAY 1 {first} 0","MP3CATPLAYRESULT",1)
            wait("restored source PCM",lambda:capture()[0]>10000)
            wait("restored source end",lambda:command("PLUG mp3 CURR")[0]==550)
            assert capture()[0]==output_counts[0]*4
            edit(1,track=first)
            print("native missing source preserves catalog/favorite and restored playback passed",flush=True)
            flags,raw=ok("PLUG mp3testoutput MP3EVENTS").split("|",1)
            assert flags=="1 1 1",flags
            events=[list(map(int,row.split(","))) for row in raw.split(";") if row]
            assert any(e[0]==6 for e in events)
            assert {first,second}.issubset({e[2] for e in events if e[0]==2})
            print("native async catalog paging, favorites, playlist edits, identity playback and events without OSD passed",flush=True)
        else:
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
                    result=ok(f"PLUG mp3testoutput MP3CMD {action} {value}")
                    assert result=="0",(action,value,result)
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
                def event_snapshot():
                    flags,raw=ok("PLUG mp3testoutput MP3EVENTS").split("|",1)
                    return flags,[list(map(int,row.split(","))) for row in raw.split(";") if row]
                wait("seek event",lambda:any(e[:2]==[4,2] for e in event_snapshot()[1]))
                wait("second track after seek",lambda:current("part2.flac"),40)
                wait("repeat wraps to first",lambda:current("part1.flac"),40)
                control(7,0); wait("loop off",lambda:state()[0][4]==0)
                control(8,1); wait("shuffle on",lambda:state()[0][5]==1)
                before=capture()[0]
                wait("shuffle playback continues",lambda:capture()[0]>before+10000)
                control(3); wait("stopped",lambda:state()[0][0]==0)
                # Snapshot is updated by the player before the main-thread broadcast.
                wait("stop event delivered",lambda:any(e[:2]==[1,0] for e in event_snapshot()[1]))
                flags,events=event_snapshot()
                assert flags=="1 1 1",flags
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
                if args.wide_pcm: print("NATIVE_LPCM24_SAMPLE_EXACT=PASS",flush=True)
                if args.alac: print("NATIVE_ALAC_SAMPLE_EXACT=PASS",flush=True)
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
        if brainz_fixture:
            brainz_fixture.close()
        print(log_path.read_text(errors="replace")[-16000:],flush=True)
    assert process.returncode==0,process.returncode
if args.cached_enriched_cover:
    # A real VDR process restart must read the setting saved with native OK.
    # Reopen a fresh, loopback-only provider for the remaining native
    # lifecycle regressions. The initial cache/opt-in checks must use no HTTP.
    restart_fixture_dir=work/"restart-provider"
    restart_fixture_dir.mkdir()
    restart_fixture=BrainzFixture(restart_fixture_dir)
    restart_log=work/"restart.log"
    with restart_log.open("w") as log:
        process=subprocess.Popen(cmd,stdin=subprocess.DEVNULL,stdout=log,stderr=subprocess.STDOUT,
                                 env={**os.environ,**stall_env,"LC_ALL":"C.UTF-8",
                                      "MP3_TEST_NO_ONLINE_HTTP":"1",**restart_fixture.env})
        try:
            wait("VDR restart",ready,40)
            assert ok("PLUG mp3 LIBONLINE")=="disabled"
            assert command(f"PLUG mp3 LIBIDENTIFY {first}")[0]==550
            with sqlite3.connect(assignment_db) as db:
                assert db.execute("SELECT mbid,kind FROM album_assignment_v1").fetchone()==(ALTERNATIVE,2)
            with sqlite3.connect(cover_cache) as db:
                assert db.execute("SELECT count(*) FROM caa_front500_v1").fetchone()[0]==2
            print("NATIVE_ONLINE_RESTART_PERSISTENCE=PASS",flush=True)
            # part2 has no local cover. After opt-in, obtain the saved
            # alternate edition from the persistent cache via native service.
            assert not (audio/"part2.png").exists()
            disabled,_=async_request(f"MP3ART {second}","MP3ARTRESULT")
            assert disabled[2:]==[0,0,0],disabled
            assert ok("PLUG mp3 LIBONLINE ON")=="enabled"
            restored,_=async_request(f"MP3ART {second}","MP3ARTRESULT")
            assert restored[2]>24 and restored[3:]==corrected[3:],(restored,corrected)
            assert not restart_fixture.requests and not restart_fixture.errors
            print("NATIVE_ONLINE_POSITIVE_CACHE_RESTART=PASS",flush=True)
            # Clear the cache through the native setup, still after restart.
            assert ok("PLUG mp3 LIBONLINE OFF")=="disabled"
            open_native_setup()
            ok("HITK Blue",250)
            wait("native cache confirmation after restart",lambda:"Clear downloaded online covers?" in
                 ok("PLUG mp3testoutput OSDMESSAGE"))
            ok("HITK Ok",250)
            wait("cache maintenance",lambda:ok("PLUG mp3 LIBCOVERSTATUS").startswith("complete:"))
            ok("HITK Yellow",250)
            wait("native cache completion",lambda:"Online cover entries cleared" in
                 ok("PLUG mp3testoutput OSDMESSAGE"))
            for _ in range(5): ok("HITK Back",250)
            wait("native setup closed",lambda:ok("PLUG mp3testoutput OSD").startswith("|"))
            with sqlite3.connect(cover_cache) as db:
                assert db.execute("SELECT count(*) FROM caa_front500_v1").fetchone()[0]==0
            with sqlite3.connect(assignment_db) as db:
                assert db.execute("SELECT count(*) FROM album_assignment_v1").fetchone()[0]==1
            print("NATIVE_ONLINE_CACHE_CLEAR=PASS",flush=True)
            # Local covers prevent any CAA request after the cache clear.
            shutil.copyfile(audio/"part1.png",audio/"part2.png")
            assert ok("PLUG mp3 LIBONLINE ON")=="enabled"
            ok("PLUG mp3 MAIN",250)
            wait("removal root",lambda:osd("MP3","Music library"))
            ok("HITK Ok",250)
            wait("removal library",lambda:osd("Music library","Artists"))
            for _ in range(3): ok("HITK Down",250)
            wait("removal all tracks",lambda:osd("Music library","All tracks"))
            ok("HITK Ok",250)
            wait("removal tracks",lambda:osd("All tracks","Part 1"))
            ok("HITK Ok",250)
            wait("removal detail",lambda:osd("Track details","Part 1"))
            ok("HITK 0",250)
            wait("removal online menu",lambda:osd("Online album information","Identify this album online"))
            ok("HITK Red",250)
            wait("removal cached assignment",lambda:"1: Remove saved album assignment" in
                 ok("PLUG mp3testoutput OSDROWS"))
            ok("HITK 1",250)
            wait("removal confirmation",lambda:"Remove saved album assignment?" in ok("PLUG mp3testoutput OSDMESSAGE"))
            ok("HITK Back",250)
            wait("removal declined",lambda:"Remove saved album assignment?" not in ok("PLUG mp3testoutput OSDMESSAGE"))
            with sqlite3.connect(assignment_db) as db:
                assert db.execute("SELECT mbid FROM album_assignment_v1").fetchone()==(ALTERNATIVE,)
            ok("HITK 1",250)
            wait("removal confirmation again",lambda:"Remove saved album assignment?" in ok("PLUG mp3testoutput OSDMESSAGE"))
            ok("HITK Ok",250)
            wait("removed assignment",lambda:ok("PLUG mp3 LIBIDENTSTATUS")=="complete: assignment removed")
            with sqlite3.connect(assignment_db) as db:
                assert db.execute("SELECT count(*) FROM album_assignment_v1").fetchone()[0]==0
                assert db.execute("SELECT count(*) FROM release_metadata_v2 WHERE mbid=?",(ALTERNATIVE,)).fetchone()[0]==1
            with sqlite3.connect(work/"music.db") as db:
                assert db.execute("SELECT count(*) FROM tracks").fetchone()[0]==2
            assert (audio/"part1.flac").exists() and (audio/"part2.flac").exists()
            print("NATIVE_ONLINE_ASSIGNMENT_REMOVE=PASS",flush=True)
            assert not restart_fixture.requests,restart_fixture.requests

            # A source modification between review and confirmation must
            # reject the selected edition, even though the OSD still offers it.
            wait("removal result displayed",lambda:"assignment removed" in ok("PLUG mp3testoutput OSDROWS"))
            ok("HITK Green",250)
            wait("fresh review",lambda:ok("PLUG mp3 LIBIDENTSTATUS")==
                 "complete: ambiguous; manual selection required")
            wait("fresh candidates displayed",lambda:ALTERNATIVE in ok("PLUG mp3testoutput OSDROWS"))
            ok("HITK Down",250)
            wait("first stale candidate",lambda:osd("Online album information",ORIGINAL))
            ok("HITK Down",250)
            wait("second stale candidate",lambda:osd("Online album information",ALTERNATIVE))
            path=audio/"part1.flac"
            st=path.stat()
            os.utime(path,ns=(st.st_atime_ns,st.st_mtime_ns+1_000_000_000))
            ok("HITK Ok",250)
            wait("stale choice prompt",lambda:"Use this MusicBrainz release?" in ok("PLUG mp3testoutput OSDMESSAGE"))
            ok("HITK Ok",250)
            wait("stale choice rejected",lambda:ok("PLUG mp3 LIBIDENTSTATUS")==
                 "failed: album files changed; rescan required")
            with sqlite3.connect(assignment_db) as db:
                assert db.execute("SELECT count(*) FROM album_assignment_v1").fetchone()[0]==0
            assert restart_fixture.requests==["search",ORIGINAL,ALTERNATIVE],restart_fixture.requests
            print("NATIVE_ONLINE_STALE_SELECTION=PASS",flush=True)

            # Add an independently tagged album only after the existing
            # two-track playback, scanner and restart acceptance is complete.
            other=audio/"part3.flac"
            subprocess.run(["ffmpeg","-nostdin","-hide_banner","-loglevel","error",
                            "-i",str(path),"-c:a","copy","-metadata","title=Part 3",
                            "-metadata","album=Other","-metadata","track=1",
                            "-metadata","MUSICBRAINZ_ALBUMID="+ORIGINAL,str(other)],check=True)
            shutil.copyfile(audio/"part1.png",audio/"part3.png")
            for _ in range(5): ok("HITK Back",250)
            wait("menu closed before rescan",lambda:ok("PLUG mp3testoutput OSD").startswith("|"))
            ok("PLUG mp3 LIBSCAN")
            # LIBSTATUS counts changed/new rows, not the total catalog size.
            # part1 changed, part3 is new, part2 remains unchanged.
            wait("changed file and other album scanned",lambda:
                 ok("PLUG mp3 LIBSTATUS")=="complete: 2 indexed; 1 unchanged; 0 incomplete sources")
            with sqlite3.connect(work/"music.db") as db:
                other_id=db.execute("SELECT id FROM tracks WHERE path='part3.flac' AND album='Other'").fetchone()[0]
                assert db.execute("SELECT count(*) FROM tracks").fetchone()[0]==3

            def open_album(part):
                ok("PLUG mp3 MAIN",250)
                wait("album root",lambda:osd("MP3","Music library"))
                ok("HITK Ok",250)
                wait("album library",lambda:osd("Music library","Artists"))
                for _ in range(3): ok("HITK Down",250)
                wait("album all tracks",lambda:osd("Music library","All tracks"))
                ok("HITK Ok",250)
                wait("album track list",lambda:osd("All tracks","Part 1"))
                for n in range(2,part+1):
                    ok("HITK Down",250)
                    wait("select album track",lambda:osd("All tracks",f"Part {n}"))
                ok("HITK Ok",250)
                wait("album details",lambda:osd("Track details",f"Part {part}"))
                ok("HITK 0",250)
                wait("album online menu",lambda:osd("Online album information"))

            # The existing job belongs to album 1, not the tagged album 2.
            # Close the first menu while the provider is held, then explicitly
            # observe the other album menu and cancel on the owning album.
            open_album(1)
            # Verify the fixture's selected album and source evidence before
            # involving the provider. Report terminal worker state instead of
            # silently waiting for a request that was rejected locally.
            with sqlite3.connect(work/"music.db") as db:
                rows=db.execute("SELECT id,path,album,artist,album_artist,disc,track,fingerprint FROM tracks ORDER BY path").fetchall()
            print("NATIVE_ONLINE_RESCAN_ROWS",rows,flush=True)
            assert [row[0] for row in rows[:2]]==[first,second],rows
            assert all(row[2]=="Continuous" and (row[4] or row[3])=="CI" for row in rows[:2]),rows
            for row in rows:
                st=(audio/row[1]).stat()
                suffix=f"|{st.st_dev}:{st.st_ino}:{st.st_size}:{st.st_mtime_ns//10**9}:{st.st_mtime_ns%10**9}:{st.st_ctime_ns//10**9}:{st.st_ctime_ns%10**9}"
                assert row[7].endswith(suffix),(row,suffix)
            restart_fixture.arm_hold()
            ok("HITK Green",250)
            def provider_entered():
                status=ok("PLUG mp3 LIBIDENTSTATUS")
                if restart_fixture.entered.is_set(): return True
                assert not restart_fixture.errors,(status,restart_fixture.errors)
                # Allow the initial remote-key dispatch, but do not hide a
                # new terminal failure behind a generic TLS timeout.
                if status!="failed: album files changed; rescan required":
                    assert not status.startswith(("failed:","complete:","cancelled:")),(status,ok("PLUG mp3testoutput OSDROWS"),restart_fixture.requests)
                return False
            try:
                wait("second provider request entered",provider_entered,5)
            except AssertionError:
                print("NATIVE_ONLINE_REVIEW_DIAGNOSTIC",ok("PLUG mp3 LIBIDENTSTATUS"),
                      ok("PLUG mp3testoutput OSD"),ok("PLUG mp3testoutput OSDROWS"),
                      ok("PLUG mp3testoutput OSDMESSAGE"),restart_fixture.requests,restart_fixture.errors,flush=True)
                raise
            wait("own job running",lambda:osd("Online album information","Album identification running"))
            ok("HITK Back",250)
            wait("left running job",lambda:osd("Track details","Part 1"))
            ok("HITK Back",250)
            wait("back to tracks",lambda:osd("All tracks","Part 1"))
            for n in (2,3):
                ok("HITK Down",250)
                wait("other track selected",lambda:osd("All tracks",f"Part {n}"))
            ok("HITK Ok",250)
            wait("other album details",lambda:osd("Track details","Part 3"))
            ok("HITK 0",250)
            wait("other album sees foreign job",lambda:osd("Online album information","Another album identification running"))
            assert ALTERNATIVE not in ok("PLUG mp3testoutput OSDROWS")
            ok("HITK Back",250)
            wait("other details restored",lambda:osd("Track details","Part 3"))
            ok("HITK Back",250)
            wait("other track restored",lambda:osd("All tracks","Part 3"))
            for n in (2,1):
                ok("HITK Up",250)
                wait("return track selected",lambda:osd("All tracks",f"Part {n}"))
            ok("HITK Ok",250)
            wait("own details restored",lambda:osd("Track details","Part 1"))
            ok("HITK 0",250)
            wait("own job still running",lambda:osd("Online album information","Album identification running"))
            ok("HITK Yellow",250)
            wait("native yellow cancellation",lambda:ok("PLUG mp3 LIBIDENTSTATUS").startswith("cancelled:"))
            restart_fixture.release.set()
            wait("cancelled TLS handler finished",restart_fixture.finished.is_set)
            assert restart_fixture.requests==["search",ORIGINAL,ALTERNATIVE,"search"],restart_fixture.requests
            for _ in range(5): ok("HITK Back",250)
            wait("menu closed before tagged request",lambda:ok("PLUG mp3testoutput OSD").startswith("|"))
            open_album(3)
            wait("tagged album has no previous result",lambda:osd("Online album information","Identify this album online"))
            ok("HITK Red",250)
            wait("tagged album wins",lambda:ok("PLUG mp3 LIBIDENTSTATUS")=="complete: tagged "+ORIGINAL)
            with sqlite3.connect(assignment_db) as db:
                assert db.execute("SELECT count(*) FROM album_assignment_v1").fetchone()[0]==0
            assert restart_fixture.requests==["search",ORIGINAL,ALTERNATIVE,"search"],restart_fixture.requests
            assert not restart_fixture.errors,restart_fixture.errors
            print("NATIVE_ONLINE_ALBUM_SWITCH_CANCEL=PASS",flush=True)

            # Exercise all three native worker families concurrently. The
            # scanner is held in the existing syscall fixture, the explicit
            # tagged-release refresh in real local TLS, and PCM must advance.
            for _ in range(5): ok("HITK Back",250)
            wait("menu closed before concurrent operations",lambda:ok("PLUG mp3testoutput OSD").startswith("|"))
            entered.unlink(missing_ok=True)
            release_fd=os.open(fifo,os.O_RDWR|os.O_NONBLOCK|os.O_CLOEXEC)
            try:
                arm.touch(exist_ok=False)
                ok("PLUG mp3 LIBSCAN FULL")
                wait("concurrent scanner entered",entered.exists)
                assert ok("PLUG mp3 LIBSTATUS").startswith("running:")
                restart_fixture.arm_hold()
                ok(f"PLUG mp3 LIBIDENTREFRESH {other_id}")
                wait("concurrent TLS lookup entered",provider_entered,5)
                assert ok("PLUG mp3 LIBIDENTSTATUS").startswith("running:")
                ok("PLUG mp3testoutput DELAY 20")
                ok("PLUG mp3testoutput PCMCAPTURE 0")
                async_request(f"MP3CATPLAY 1 {first} 0","MP3CATPLAYRESULT",1)
                wait("PCM during scan and TLS",lambda:capture()[0]>10000)
                assert ok("PLUG mp3 LIBSTATUS").startswith("running:")
                assert ok("PLUG mp3 LIBIDENTSTATUS").startswith("running:")
                assert query(1)[0][-1]==3
                assert ok("PLUG mp3 LIBIDENTCANCEL")=="Cancellation requested"
                assert ok("PLUG mp3 LIBCANCEL")=="Cancellation requested"
                wait("concurrent refresh cancelled",lambda:ok("PLUG mp3 LIBIDENTSTATUS").startswith("cancelled:"))
            finally:
                restart_fixture.release.set()
                arm.unlink(missing_ok=True)
                os.write(release_fd,b"R")
                os.close(release_fd)
            wait("concurrent scan cancelled",lambda:ok("PLUG mp3 LIBSTATUS").startswith("cancelled:"))
            wait("concurrent playback complete",lambda:command("PLUG mp3 CURR")[0]==550,40)
            assert capture()[0]==output_counts[0]*4,capture()
            assert restart_fixture.requests==["search",ORIGINAL,ALTERNATIVE,"search",ORIGINAL],restart_fixture.requests
            assert not restart_fixture.errors,restart_fixture.errors
            ok("PLUG mp3 LIBSCAN")
            wait("concurrent scan recovery",lambda:ok("PLUG mp3 LIBSTATUS").startswith("complete:"))
            assert query(1)[0][-1]==3
            print("NATIVE_ONLINE_SCAN_PLAYBACK_CONCURRENT=PASS",flush=True)
        finally:
            restart_fixture.release.set()
            if process.poll() is None:
                process.terminate()
                try: process.wait(timeout=20)
                except subprocess.TimeoutExpired:
                    process.kill(); process.wait()
                    raise AssertionError("restarted VDR shutdown timed out")
            restart_fixture.close()
            print(restart_log.read_text(errors="replace")[-4000:],flush=True)
        assert process.returncode==0,process.returncode
log_text=log_path.read_text(errors="replace")
if args.mode not in ("disabled","large-osd","decoder-stall","mixed-soak"):
    assert "using prefetched catalog decoder" in log_text,"next decoder was not prepared in time"
if args.mode=="mp3":
    # Dedicated libmad run, not sndfile (which already trims MP3 padding).
    assert log_text.count("validated Xing/LAME audible samples=")>=2,log_text[-1000:]
if args.mode not in ("disabled","large-osd","decoder-stall","mixed-soak"): print("native next catalog decoder prefetch verified",flush=True)
# Re-run the same 100k fixture and key sequence with the original idle wait.
# Both variants use real VDR; timings are descriptive, not a threshold gate.
if args.mode=="large-osd" and not args.osd_baseline:
    subprocess.run([sys.executable,__file__,str(vdr),str(plugins),
                    str(work.with_name(work.name+"-baseline")),
                    "--mode","large-osd","--osd-baseline"],check=True)

