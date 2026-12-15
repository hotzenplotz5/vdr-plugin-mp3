#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
shopt -s nullglob
mp3=(vdr-plugin-mp3_*.deb)
mplayer=(vdr-plugin-mplayer_*.deb)
[[ ${#mp3[@]} == 1 && ${#mplayer[@]} == 1 ]]
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for p in "${mp3[0]}" "${mplayer[0]}"; do
    dpkg-deb -I "$p"
    dpkg-deb -c "$p"
    deps=$(dpkg-deb -f "$p" Depends)
    echo "VDR_PACKAGE_DEPENDS=$deps"
    grep -qE 'vdr-abi-|vdr \(' <<<"$deps"
    dpkg --compare-versions "$(dpkg-deb -f "$p" Version)" gt '0.10.5-1'
done
dpkg-deb -x "${mp3[0]}" "$tmp/mp3"
dpkg-deb -x "${mplayer[0]}" "$tmp/mplayer"
dpkg-deb -e "${mp3[0]}" "$tmp/control"
m="$tmp/mp3"
v="$tmp/mplayer"
mp3so=("$m"/usr/lib/vdr/plugins/libvdr-mp3.so.*)
mplayerso=("$v"/usr/lib/vdr/plugins/libvdr-mplayer.so.*)
[[ ${#mp3so[@]} == 1 && ${#mplayerso[@]} == 1 ]]
[[ "${mp3so[0]##*.so.}" == "${mplayerso[0]##*.so.}" ]]
readelf -d "${mp3so[0]}" | tee "$tmp/mp3-needed"
readelf -d "${mplayerso[0]}" | tee "$tmp/mplayer-needed"
for lib in libsqlite3 libtag libutf8proc libcurl libjson-c libswresample libavformat libavcodec; do
    grep -q "NEEDED.*$lib" "$tmp/mp3-needed"
    if grep -q "NEEDED.*$lib" "$tmp/mplayer-needed"; then
        echo "Unexpected catalog dependency on MPlayer: $lib" >&2
        exit 1
    fi
done
for lib in libswresample libavformat libavcodec; do
    dpkg-deb -f "${mp3[0]}" Depends | grep -q "$lib"
    if dpkg-deb -f "${mplayer[0]}" Depends | grep -q "$lib"; then
        echo "Unexpected direct audio library dependency on MPlayer: $lib" >&2
        exit 1
    fi
done
test -x "$m/usr/share/vdr-plugin-mp3/mount"
test -x "$m/usr/share/vdr-plugin-mp3/image_convert"
test -f "$m/etc/vdr/plugins/mp3sources.conf"
test -L "$m/var/lib/vdr/plugins/mp3sources.conf"
test -d "$m/var/lib/vdr-plugin-mp3"
test -d "$m/var/cache/vdr-plugin-mp3/images"
test -f "$m/usr/include/vdr/plugins/mp3/service.h"
test -x "$v/usr/share/vdr-plugin-mplayer/mount"
test -x "$v/usr/share/vdr-plugin-mplayer/mplayer"
test -f "$v/etc/vdr/conf.avail/mplayer.conf"
test -f "$v/etc/vdr/plugins/vdrmplayer.sh.conf"
test -f "$v/etc/vdr/plugins/mplayersources.conf"
grep -Fxq /etc/vdr/plugins/mp3sources.conf "$tmp/control/conffiles"
sh -n "$tmp/control/postinst"
if find "$m/var/lib/vdr-plugin-mp3" -type f | grep -q .; then
    echo "Unexpected state files in package" >&2
    exit 1
fi
# No online paths are injected into the shipped VDR configuration.
if grep -R -E -- '--online-(cover-cache|enrichment-db)=' "$m/etc/vdr"; then
    echo "Unexpected default online opt-in" >&2
    exit 1
fi
echo "MP3_DEBIAN_PACKAGE_CONTENTS=PASS"
