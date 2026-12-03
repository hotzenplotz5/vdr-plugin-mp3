#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Create a self-contained Debian source tree from a committed fork snapshot.

Use committed Debian packaging when available; older snapshots fall back
to the digest-pinned original yaVDR archive. Preserve original helpers,
conffiles and copyright. Binary builds need neither git nor network.
"""
import argparse
import datetime
import hashlib
import io
import pathlib
import re
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request

BASE = "https://ppa.launchpadcontent.net/yavdr/experimental-vdr/ubuntu/pool/main/v/vdr-plugin-mp3/"
TEMPLATE = "vdr-plugin-mp3_0.10.5-0yavdr0~focal.debian.tar.xz"
SHA256 = "3d64a2315086b0039169f28d3fedc37807e37e8d80324d24f5621ec756f0ae52"
MAINTAINER = "hotzenplotz5 <hotzenplotz5@gmx.de>"
ROOT = pathlib.Path(__file__).resolve().parent.parent


def git(*args):
    return subprocess.check_output(["git", "-C", str(ROOT), *args], text=True).strip()


def replace(path, before, after):
    text = path.read_text()
    if text.count(before) != 1:
        raise RuntimeError(f"expected one packaging anchor in {path.name}: {before!r}")
    path.write_text(text.replace(before, after))


def extract(data, path):
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:*") as archive:
        archive.extractall(path, filter="data")


def stage(args):
    revision = git("rev-parse", "--verify", args.ref + "^{commit}")
    epoch = int(git("show", "-s", "--format=%ct", revision))
    stamp = datetime.datetime.fromtimestamp(epoch, datetime.timezone.utc)
    release_header = subprocess.check_output(
        ["git", "-C", str(ROOT), "show", revision + ":version.h"], text=True)
    release = re.search(r'^#define PLUGIN_RELEASE "([0-9.]+)"', release_header, re.M).group(1)
    committed_packaging = subprocess.run(
        ["git", "-C", str(ROOT), "cat-file", "-e", revision + ":debian/control"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0
    prefix = f"{release}+snapshot+build" if committed_packaging else f"{release}+git"
    upstream = f"{prefix}{stamp:%Y%m%d%H%M%S}.{revision[:12]}"
    version = f"{upstream}-1~{args.series}1"
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    dest = out / f"vdr-plugin-mp3-{upstream}"
    orig = out / f"vdr-plugin-mp3_{upstream}.orig.tar.gz"
    if dest.exists() or orig.exists():
        raise RuntimeError("source destination already exists; use a clean output directory")
    template = None
    if args.template or not committed_packaging:
        if args.template:
            template = args.template.read_bytes()
        else:
            with urllib.request.urlopen(BASE + TEMPLATE, timeout=45) as response:
                template = response.read(1024 * 1024 + 1)
        if hashlib.sha256(template).hexdigest() != SHA256:
            raise RuntimeError("yaVDR packaging template digest mismatch")
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        work = pathlib.Path(tmp)
        source = work / dest.name
        source.mkdir()
        archive = subprocess.check_output(["git", "-C", str(ROOT), "archive", revision])
        extract(archive, source)
        if committed_packaging:
            shutil.move(str(source / "debian"), work / "debian")
        else:
            # Reapply the traditional Debian FHS defaults against exact current
            # source anchors; do not apply the outdated Makefile patch.
            replace(source / "data-mp3.c", 'const char *imagecache = "/var/cache/images/mp3";',
                    'const char *imagecache = "/var/cache/vdr-plugin-mp3/images";')
            replace(source / "data-mp3.c", 'const char *imageconv  = "image_convert.sh";',
                    'const char *imageconv  = "/usr/share/vdr-plugin-mp3/image_convert";')
            replace(source / "data.c", 'const char *mountscript = "mount.sh";',
                    'const char *mountscript = "/usr/share/vdr-plugin-mp3/mount";')
            replace(source / "player-mplayer.c", 'const char *MPlayerCmd = "mplayer.sh";',
                    'const char *MPlayerCmd = "/usr/share/vdr-plugin-mplayer/mplayer";')
        # The staged source is the orig tarball; no build-time patch/download.
        subprocess.run(["tar", "--sort=name", f"--mtime=@{epoch}", "--owner=0",
                        "--group=0", "--numeric-owner", "-czf", str(orig),
                        "-C", str(work), source.name], check=True,
                       env={**__import__("os").environ, "GZIP": "-n"})
        if committed_packaging:
            deb = source / "debian"
            shutil.move(str(work / "debian"), deb)
            (deb / "source/format").write_text("3.0 (quilt)\n")
            old = (deb / "changelog").read_text()
            (deb / "changelog").write_text(
                f"vdr-plugin-mp3 ({version}) {args.series}; urgency=medium\n\n"
                f"  * Development snapshot {revision}.\n\n"
                f" -- {MAINTAINER}  {stamp:%a, %d %b %Y %H:%M:%S +0000}\n\n" + old)
            shutil.move(str(source), dest)
            print(f"SOURCE_DIR={dest}")
            print(f"VERSION={version}")
            return dest
        extract(template, source)
        deb = source / "debian"
        required = ("rules", "control", "copyright", "changelog", "mount.sh",
                    "mplayer.sh", "mplayer.conf", "vdrmplayer.sh.conf",
                    "mplayersources.conf", "vdr-plugin-mp3.install",
                    "vdr-plugin-mplayer.install", "vdr-plugin-mp3.postinst",
                    "vdr-plugin-mp3.dirs", "vdr-plugin-mplayer.links",
                    "vdr-plugin-mp3.links")
        for name in required:
            if not (deb / name).is_file():
                raise RuntimeError(f"missing yaVDR packaging file {name}")
        patches = deb / "patches"
        if patches.exists():
            names = {line.split()[0] for line in (patches / "series").read_text().splitlines()
                     if line.strip() and not line.lstrip().startswith("#")}
            expected = {"10_debian-fhs-defaults.patch", "20_Makefile-fix.patch"}
            if names - expected:
                raise RuntimeError(f"unreviewed yaVDR patches: {names - expected}")
            patches.rename(deb / "legacy-patches")
        overlay = source / "packaging/debian"
        shutil.copy2(overlay / "rules", deb / "rules")
        shutil.copy2(overlay / "control", deb / "control")
        shutil.copy2(overlay / "README.Debian", deb / "README.Debian")
        (deb / "rules").chmod(0o755)
        (deb / "source").mkdir(exist_ok=True)
        (deb / "source/format").write_text("3.0 (quilt)\n")
        # Retain original copyright and append the fork notice.
        with (deb / "copyright").open("a") as copyright:
            copyright.write("\nFork modifications: VDR MP3 fork contributors, 2026.\n"
                            "GPL-2.0-or-later; see COPYING.\n")
        old = (deb / "changelog").read_text()
        (deb / "changelog").write_text(
            f"vdr-plugin-mp3 ({version}) {args.series}; urgency=medium\n\n"
            f"  * Development snapshot {revision}.\n"
            "  * Native optional SQLite music catalog, TagLib and Unicode search.\n"
            "  * Compile online covers and album identification; runtime opt-in only.\n"
            "  * Preserve both legacy VDR plugin packages and yaVDR helpers.\n\n"
            f" -- {MAINTAINER}  {stamp:%a, %d %b %Y %H:%M:%S +0000}\n\n" + old)
        # Existing files remain conffiles; no forced activation of the
        # catalog and no removal of user databases or playlists.
        with (deb / "vdr-plugin-mp3.dirs").open("a") as dirs:
            dirs.write("\nvar/lib/vdr-plugin-mp3\n")
        postinst = deb / "vdr-plugin-mp3.postinst"
        replace(postinst, "#DEBHELPER#", """if [ "$1" = configure ]; then
    for dir in /var/lib/vdr-plugin-mp3 /var/cache/vdr-plugin-mp3/images; do
        if [ ! -L "$dir" ] && [ -d "$dir" ]; then
            chown vdr:vdr "$dir"
        fi
    done
fi

#DEBHELPER#""")
        # Ensure both mount helpers remain usable with only one plugin installed.
        # MPlayer's original conffile supplies the MPlayer-specific mount path.
        mplayer_conf = (deb / "mplayer.conf").read_text()
        if "/usr/share/vdr-plugin-mplayer/mount" not in mplayer_conf:
            raise RuntimeError("review MPlayer mount argument in original conffile")
        shutil.move(str(source), dest)
    print(f"SOURCE_DIR={dest}")
    print(f"VERSION={version}")
    return dest


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--series", choices=("noble", "resolute"), required=True)
    parser.add_argument("--ref", default="HEAD")
    parser.add_argument("--output", type=pathlib.Path, required=True)
    parser.add_argument("--template", type=pathlib.Path, help="offline copy of pinned yaVDR archive")
    stage(parser.parse_args())
