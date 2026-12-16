"""Compare the actual local reader to FFmpeg CLI PCM, no VDR or network."""
import pathlib
import subprocess
import sys
exe, root = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
root.mkdir(parents=True, exist_ok=True)
for label, codec, extension in (("alac","alac",".m4a"), ("aac","aac",".m4a"),
                                ("adts","aac",".aac"), ("wmav1","wmav1",".wma"),
                                ("wmav2","wmav2",".wma")):
    path = root / (label + extension)
    raw = root / (label + ".s32")
    subprocess.run(["ffmpeg","-v","error","-y","-f","lavfi","-i",
                    "aevalsrc=0.4*sin(2*PI*431*t)|0.3*cos(2*PI*617*t):s=48000:d=2.1",
                    "-c:a",codec,"-metadata","title=AV fixture",str(path)],check=True)
    subprocess.run(["ffmpeg","-v","error","-y","-i",str(path),"-f","s32le",str(raw)],check=True)
    subprocess.run([str(exe),str(path),str(raw),label],check=True)
