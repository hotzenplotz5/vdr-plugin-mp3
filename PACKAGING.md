# Ubuntu/yaVDR development packages

This is pre-release packaging, not an installation approval. Daily PPA
publication is not yet verified. Both original binary names (`vdr-plugin-mp3`, `vdr-plugin-mplayer`)
remain separate. The release number in version.h is unchanged.

## Reproduce from a committed revision

Use a clean non-production checkout and a disposable build environment
with matching target-series `vdr-dev`, debhelper, pkg-config, gettext,
compiler and all dependencies from debian/control.

```sh
python3 packaging/prepare-debian.py --series noble --output ../mp3-package-noble
python3 packaging/prepare-debian.py --series resolute --output ../mp3-package-resolute
```

The helper prints SOURCE_DIR and VERSION. It reads a committed revision
(`--ref SHA` defaults to HEAD), uses committed debian/ when present and
stages an independent Debian quilt source tree with an orig tarball.
For historical revisions without debian/, the exact pinned original
yaVDR archive is still required; `--template FILE` supplies an offline copy. Do not edit the staged source independently
of its orig tarball. No git or network is needed within the binary build.

In the printed SOURCE_DIR, create the complete unsigned source package:

```sh
dpkg-buildpackage -S -us -uc -sa
```

Re-extract the generated .dsc in an isolated target-series build
environment and run `dpkg-buildpackage -b -us -uc -j2`. See
.github/workflows/debian-packages.yml for the complete procedure.

## Template and compatibility

Original signed descriptor:
https://ppa.launchpadcontent.net/yavdr/experimental-vdr/ubuntu/pool/main/v/vdr-plugin-mp3/vdr-plugin-mp3_0.10.5-0yavdr0~focal.dsc

The archive digest is pinned; signature verification has not been
performed independently. The old FHS and Makefile patches are not
applied blindly to the modern fork. Helpers, conffiles, Debian packaging
history and copyright are retained. Runtime configuration remains
unchanged unless the user opts into the library. The updated development
profile additionally compiles CAA and MusicBrainz support using libcurl
and json-c; neither online database is configured or created by package
scripts. MPlayer must retain no direct catalog/online ELF dependencies. Package ownership is
set on the state directory, not recursively on arbitrary music sources.

## CI evidence

- [Run 46236275108](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46236275108):
  source and binary packages for Noble and Resolute (amd64), both
  successful, exact commit f5ce7e79a6eedcb03569e7312b6a8b30457b39e4.
  Package contents, VDR ABI dependency and ELF library isolation verified.
- Stock VDR 2.6.0 (Noble) and 2.6.9 (Resolute); generated dependency
  vdr-abi-2.6.0-debian. Not approved for the user's 2.8.4 yaVDR.
- [Run 46236613613](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46236613613):
  4/4 passed at c8faa0117a080ff03e56fa987b5bfcf4aa9b5c34.
  All four builds verified package contents, actual legacy upgrades and
  installed plugin loading. Actual apt downloads came from
  ppa:seahawk1986-hotmail/vdr-2.8.4 for both target series.
  Noble job 141263942308 used vdr-dev 2.8.4-0yavdr1~noble and
  upgraded the old 0.10.5-1yavdr7~noble packages; Resolute job
  141263942420 used vdr-dev 2.8.4-0yavdr1~resolute and upgraded
  0.10.5-1yavdr13~resolute. Both depend on vdr-abi-2.8.4-0yavdr
  and VDR loaded both plugins (2.8.4/14).
  Configuration edits survived the upgrade, state/cache directory
  permissions were verified as vdr, and a DB sentinel survived reinstall.
  Target artifacts: 15300586578 (Noble), 15300685674 (Resolute).
  Package version: 0.10.5+git20261129070822.c8faa0117a08-1~noble1
  or -1~resolute1. Workflow inputs allow an explicit matching PPA
  and supplemental dependency PPA. Physical audio/OSD is not tested.

## Updated development package validation (pending)

The existing Noble/Resolute stock and Seahawk 2.8.4 matrix now builds
with WITH_MUSIC_ONLINE_COVERS=1 and WITH_MUSIC_ONLINE_METADATA=1.
Verify package ELF dependencies, shipped configuration, installed plugin
help, upgrade preservation, and absence of online state created during
package installation. In both Seahawk target containers, compile only
the existing test output device against installed vdr-dev and exercise
the installed binary as vdr in isolated temporary directories: classic
disabled-library PCM, catalog and service operations, preseeded offline
CAA cache and local TLS MusicBrainz review, cancellation and restart,
controlled scan stall, unavailable-source recovery, schema v6 and SQLite
integrity. FFmpeg and OpenSSL are installed explicitly for the test.
Reinstall checks byte-for-byte preservation of nonempty test SQLite
files at all three documented state paths; no package script activates
the catalog or online services. ca-certificates is recommended for
optional provider TLS. No actual provider call, production service start
or physical playback.
Results pending. Run 46421467336 failed all four jobs at the initial
Ubuntu archive index refresh before checkout or compilation. The follow-up
20d91c6 configures bounded apt retries and fails explicitly on incomplete
index downloads, without altering archive signature verification.
Retry run 46421931357 also failed all four jobs at the archive connection
stage. 4561bb4 switches only the disposable container's Ubuntu archive
URIs to HTTPS, using the hosted runner's read-only certificate bundle
for initial CA installation, then the container's installed trust store.
On failed initial index refresh it falls back to the signed Ubuntu
mirror at mirrors.edge.kernel.org; target series, pockets, components
and Signed-By are unchanged. Neither TLS nor archive signatures are
disabled. Run 46424594714 stock Resolute passed; subsequent run
46424851001 stock Noble passed all checks, while stock Resolute failed
mirror downloads. Both Seahawk 2.8.4 jobs on ca4960c (Noble 141869067745,
Resolute 141869067636) built and passed package contents, actual archive
upgrade, byte-for-byte preservation of all three test database files,
online opt-in and installed plugin loading. The subsequent native
runtime fixture failed before playback because fresh containers had
no channels.conf. 5517cf4 seeds a synthetic channel only inside the
temporary fixture. Target native runtime and artifact publication
still pending. No PPA upload.

## Launchpad preparation

Use a separate source package upload with a target archive selected by
the maintainer and matching VDR PPA dependency registered for Noble and
Resolute. Do not add a PPA URL to Build-Depends. Ensure the archive's
published version is older before any upload. The package source name
stays vdr-plugin-mp3, and its build generates the actual vdr ABI
dependency from the archive's vdr-dev package. A new source snapshot
version derives from the commit timestamp and SHA.

Artifacts from CI are unsigned. For an authorized publication, sign
the complete _source.changes with the maintainer's registered OpenPGP
key using debsign, then upload the signed source package to the chosen
PPA via dput. Do not upload the binary .deb files to Launchpad or share
the private signing key. No archive, recipe or upload has been created
or changed by this packaging batch.

The committed root debian/ also supports direct Git recipes, using
3.0 (native) and a development snapshot base version without a Debian
revision. The manual source-preparation path above remains available.
For the daily PPA, select Resolute and the actual Seahawk VDR 2.8.3 PPA.
Recipe (after the existing Git import is current):

```text
# git-build-recipe format 0.4 deb-version {debversion}+daily3+{time}+r{revno}+g{git-commit}
lp:~hotzenplotz5/vdr-suite/+git/vdr-plugin-mp3 master
```

The existing Seahawk CI jobs default to VDR 2.8.3 and build a native
source snapshot directly from committed debian/. Two additional, non-gating
Seahawk package matrix jobs select VDR 2.8.4 (Noble and Resolute) on push,
with the corresponding target-series vdr-dev and virtual ABI dependency.
Explicit 2.8.4 validation remains selectable with the workflow's vdr_version
input. Ubuntu stock jobs retain manual quilt source preparation. These are
isolated CI builds, not a PPA upload or productive yaVDR installation. The 581e340 stock builds passed;
retry Resolute job 144571444538 resolved 2.8.3-0yavdr0~resolute but the old
2.8.4 expectation stopped the build. New CI and actual PPA publication
still need verification. Optional native Skin Designer integration, MLD and hardware
output acceptance remain separate tasks.

## Library activation

See debian/README.Debian. Set
`--library-db=/var/lib/vdr-plugin-mp3/music.db` in the existing
MP3 plugin configuration to enable the catalog manually. No automatic
database migration is performed by package scripts; back up local
settings, playlists and databases before an upgrade.

To opt in to online features in the existing MP3 configuration, after
enabling the local catalog, use distinct local paths:

```text
--online-cover-cache=/var/lib/vdr-plugin-mp3/online-cover.db
--online-enrichment-db=/var/lib/vdr-plugin-mp3/online-enrichment.db
```

The second argument is optional and enables explicit MusicBrainz
identification; cover-only mode never searches by artist/title.
See README for data sent, local artwork precedence, and runtime disable.
Back up the catalog and both online databases before upgrades. The
first explicit scan migrates older supported catalog schemas to v6.
No package script performs migration, activates online access or uploads
any collection data.
