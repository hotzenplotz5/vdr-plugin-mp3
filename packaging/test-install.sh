#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# CI only: runs inside an isolated Ubuntu container. Do not use on a host.
set -euo pipefail
shopt -s nullglob
[[ -f /.dockerenv || -f /run/.containerenv ]] || { echo "Disposable container required"; exit 1; }
mp3=(./vdr-plugin-mp3_*.deb)
mplayer=(./vdr-plugin-mplayer_*.deb)
[[ ${#mp3[@]} == 1 && ${#mplayer[@]} == 1 ]]
# Prevent package service starts in the test container.
printf '#!/bin/sh\nexit 101\n' >/usr/sbin/policy-rc.d
chmod 755 /usr/sbin/policy-rc.d
# Test the actual archive upgrade if both existing packages are installable.
if apt-get -s install --no-install-recommends vdr-plugin-mp3 vdr-plugin-mplayer >/tmp/legacy-plan.log 2>&1; then
    cat /tmp/legacy-plan.log
    apt-get install -y --no-install-recommends vdr-plugin-mp3 vdr-plugin-mplayer
    dpkg-query -W vdr vdr-plugin-mp3 vdr-plugin-mplayer
    printf '# upgrade regression sentinel\n' >>/etc/vdr/plugins/mp3sources.conf
    printf '# upgrade regression sentinel\n' >>/etc/vdr/plugins/mplayersources.conf
    sha256sum /etc/vdr/plugins/mp3sources.conf /etc/vdr/plugins/mplayersources.conf >/tmp/vdr-source-hashes
    apt-get install -y --no-install-recommends -o Dpkg::Options::=--force-confold "${mp3[0]}" "${mplayer[0]}"
    sha256sum -c /tmp/vdr-source-hashes
    echo MP3_LEGACY_PACKAGE_UPGRADE=PASS
else
    cat /tmp/legacy-plan.log
    echo MP3_LEGACY_PACKAGE_UPGRADE=NOT_AVAILABLE
    apt-get install -y --no-install-recommends "${mp3[0]}" "${mplayer[0]}"
fi
test "$(dpkg-query -W -f='${Version}' vdr-plugin-mp3)" = "$(dpkg-deb -f "${mp3[0]}" Version)"
test "$(dpkg-query -W -f='${Version}' vdr-plugin-mplayer)" = "$(dpkg-deb -f "${mplayer[0]}" Version)"
runuser -u vdr -- test -w /var/lib/vdr-plugin-mp3
runuser -u vdr -- test -w /var/cache/vdr-plugin-mp3/images
# Use nonempty SQLite state in all three opt-in databases, after proving
# that the package itself did not create them. A reinstall must not
# overwrite state even when the new optional features are compiled in.
for name in music online-cover online-enrichment; do
    db="/var/lib/vdr-plugin-mp3/$name.db"
    test ! -e "$db"
    runuser -u vdr -- python3 - "$db" <<'PY'
import sqlite3
import sys
with sqlite3.connect(sys.argv[1]) as db:
    db.execute("CREATE TABLE ci_preserve (value TEXT NOT NULL)")
    db.execute("INSERT INTO ci_preserve VALUES ('unchanged')")
PY
done
sha256sum /var/lib/vdr-plugin-mp3/{music,online-cover,online-enrichment}.db >/tmp/vdr-db-hashes
apt-get install -y --reinstall --no-install-recommends -o Dpkg::Options::=--force-confold "${mp3[0]}"
sha256sum -c /tmp/vdr-db-hashes
echo MP3_PACKAGE_DATABASE_PRESERVATION=PASS
# Remove only the test-created sentinel databases in this disposable
# container before checking that the plugin help/default path is inert.
rm /var/lib/vdr-plugin-mp3/{music,online-cover,online-enrichment}.db
vdr -L /usr/lib/vdr/plugins -P mp3 -P mplayer --version | tee /tmp/vdr-package-versions
grep -E '^mp3 \(' /tmp/vdr-package-versions
grep -E '^mplayer \(' /tmp/vdr-package-versions
if [[ "${TARGET_PROFILE:-}" == seahawk ]]; then
    grep -F "vdr (${EXPECTED_VDR_VERSION:-2.8.3}/" /tmp/vdr-package-versions
fi
vdr -L /usr/lib/vdr/plugins -P mp3 --help >/tmp/vdr-package-help
for option in --library-db --online-cover-cache --online-enrichment-db; do
    grep -F -- "$option=" /tmp/vdr-package-help
done
# Ensure package maintainer scripts did not create or enable online state.
test ! -e /var/lib/vdr-plugin-mp3/online-cover.db
test ! -e /var/lib/vdr-plugin-mp3/online-enrichment.db
echo MP3_PACKAGE_ONLINE_OPT_IN=PASS
echo MP3_PACKAGE_INSTALL_AND_LOAD=PASS
