#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Test the installed target ABI in a disposable package CI container.
set -euo pipefail
shopt -s nullglob
[[ -f /.dockerenv || -f /run/.containerenv ]] || { echo "Disposable container required"; exit 1; }
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
chmod 0755 "$tmp"
mkdir -p "$tmp/vdr" "$tmp/plugins" "$tmp/work"
chown vdr:vdr "$tmp/work"
ln -s "$(command -v vdr)" "$tmp/vdr/vdr"
for name in sources.conf channels.conf; do
    found=false
    for dir in /var/lib/vdr /etc/vdr /usr/share/vdr; do
        if [[ -f "$dir/$name" ]]; then
            install -m 0644 "$dir/$name" "$tmp/vdr/$name"
            found=true
            break
        fi
    done
    [[ "$found" == true ]] || { echo "Installed VDR configuration missing: $name"; exit 1; }
done
mp3=(/usr/lib/vdr/plugins/libvdr-mp3.so.*)
[[ ${#mp3[@]} == 1 ]]
abi=${mp3[0]##*.so.}
ln -s "${mp3[0]}" "$tmp/plugins/"
# Compile the existing test-only VDR sink against the installed headers.
g++ -std=c++17 -shared -fPIC -pthread -I/usr/include -o "$tmp/plugins/libvdr-mp3testoutput.so.$abi" "$root/tests/native-output.c"
cc -shared -fPIC -Wall -Wextra -Werror "$root/tests/native-io-stall.c" -ldl -lcurl -o "$tmp/native-io-stall.so"
# Use isolated config, state and media directories under /tmp, no real
# network provider calls, and no system VDR service start or restart.
runuser -u vdr -- env LC_ALL=C.UTF-8 python3 "$root/tests/native-gapless.py" "$tmp/vdr" "$tmp/plugins" "$tmp/work/disabled" --mode disabled
runuser -u vdr -- env LC_ALL=C.UTF-8 python3 "$root/tests/native-gapless.py" "$tmp/vdr" "$tmp/plugins" "$tmp/work/catalog" --mode services --io-stall-shim "$tmp/native-io-stall.so" --cached-online-cover --cached-enriched-cover
python3 - "$tmp/work/catalog/music.db" <<'PY'
import sqlite3
import sys
with sqlite3.connect(sys.argv[1]) as db:
    assert db.execute("PRAGMA user_version").fetchone()[0] == 6
    assert db.execute("PRAGMA integrity_check").fetchone()[0] == "ok"
    assert db.execute("SELECT count(*) FROM tracks").fetchone()[0] == 3
PY
# The enriched fixture adds a third track, exercises a local TLS
# MusicBrainz endpoint, and verifies positive CAA cache restart.
echo MP3_PACKAGE_NATIVE_ONLINE_FIXTURE=PASS
echo MP3_PACKAGE_NATIVE_RUNTIME=PASS
