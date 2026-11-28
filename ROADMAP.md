# VDR MP3 modernization roadmap

Goal: a standalone VDR music center combining the existing player with Muggle-inspired library navigation. VDR-Suite remains an optional client.

## Initial source inspection (2026-11-28)
Baseline: e48c8008e63bc8c5cb8d1edef78fdc5b11442eac (master).
- version.h: release 0.10.5; HISTORY records GCC 11 fix in 0.10.4.
- Makefile builds MP3 and MPlayer, uses VDR source-tree layout, libmad/libid3tag and optional libsndfile/libvorbisfile; OSS is opt-in. Preserve both targets.
- decoder.c already detects sndfile, Vorbis and MP3 decoders (including streams). Actual FLAC/Opus support depends on library version and decoder behavior; verify playback before adding another decoder. decoder-snd.c currently falls back to filename/CDDB rather than reading normal sndfile tags.
- decoder.h contains cSongInfo and threaded cInfoCache; existing id3info.cache is not a searchable music catalog. cPlayManager and background scan facilities exist; examine reuse and lifetime before extending.
- README documents existing cover/background conversion and cache. Preserve this fallback, native replay UI, sources and playlists.
- mp3.c already exports MP3-Play-v1 and MP3-Test-v1 and SVDRP PLAY/TEST/CURR. Extend, do not replace these contracts. Replay notifications in ShowProgress are not sufficient for a visibility-independent event contract.
- README build instructions are historical; actual VDR 2.8.4 compatibility not verified. Initial inspection is partial; no build or runtime tests executed yet.

## Progress: sndfile and metadata (2026-11-28)
- Baseline CI definition: 7e3df4ae2e019f5712f14b98a89ac95ac81eb8a1; no verified job logs. Connector exposes PR workflow runs only; combined commit status empty. Local VDR and sndfile development headers missing, and git ls-remote fails DNS. Full plugin build and VDR runtime acceptance remain open.
- 1b94e8e1e83c184adc3bbbc00923a834ab13d7b6: full-width sndfile seek return value and invalid parameter guards. a476052ff73b54e1543afe7be4bd0329a3e1d56f: duration derived from full-width frame count, legacy int fields bounded.
- 6cdd60989b962fe234ad442153efd8223aa2d787, 9b472a87829e540ecb7163e41d5a907c2eeccb60, 2e325af98ecb029399f79472407a489857751c8d: embedded title, artist, album and date/year read from sndfile; preserve filename/CDDB fallbacks and handle both legacy and UTF-8 sampler spellings.
- 169065cf3efc71c9b1c75d0dec658de98f49848d, 633063a03e898afb680fcc15b7324d52036e91a2: cache v9 refreshes local old SND entries on demand; removable caches remain intact, values with '=' preserved. Refreshed entries may need normalization analysis again.
- Local library-only probe (Python soundfile 0.13.1, libsndfile 1.2.2, ffmpeg-generated 0.15-second stereo 48 kHz fixtures): FLAC, WAV, Ogg Vorbis, Ogg Opus and MP3 each returned 128 int32 frames, sought to frame 10, and returned UTF-8 title "Grüße = Test", artist "Künstler", album "Album", date "2024-03-01". AAC in M4A was not recognized. This is not a VDR playback test or a build of the changed C++ plugin. Library behavior is version/build-dependent.
- Next: obtain actual build logs; verify decoder selection on modern libsndfile (now also accepts MP3/Ogg), preserve specialized decoder behavior, investigate seek/read synchronization, validate metadata/cache migration in VDR, then implement optional SQLite catalog.

## Progress: seek synchronization and catalog core (2026-11-28)
- c5ec2e9151162ceb7db022ec2a7b5176fa31d8cb / ed0ea102a81becdf3f7c1761b158a2d547eb55db: initialize sndfile read state and serialize seek with an in-flight background read; avoid seeking during a validity probe of a playing decoder. A seek now waits for the active read to finish (slow/unavailable NAS and shutdown latency require runtime validation). No plugin build or VDR runtime test yet.
- Decoder selection review: modern sndfile can claim MP3/Vorbis; native decoders also reuse metadata cache entries without checking the cached decoder ID. Do not reorder probes until cache identity and fallback behavior are tested; this remains open.
- f1c671de374fb5e977c4c272686f8e96ad308457: independent C++11 SQLite catalog core (schema v1, application ID, transactional initialization, source/path identity, stable ID on update, indexes for artist/album/genre, 64-bit size/timestamps/duration). One owning worker thread; no VDR dependency. Not wired into plugin or build yet, no runtime database created by plugin. Unicode case-insensitive ordering is not yet implemented (SQLite NOCASE is ASCII-only).
- 9ec3d9d01b7b4051c5ed088acdd6a94bd134d764 / 39e5f7081d775eb54930784c00a268ae904d3e88: smoke test compiled and executed locally against SQLite 3.46.1 with `g++ -std=c++11 -Wall -Wextra -Werror -pedantic music-library-test.c -lsqlite3 -o test && ./test` -> `music library smoke test passed`. Verified local Git blob hashes match repository: header 91101d51297f58fe21e705a5c90383f3f27d9df8, test 7c5bd8790b54603729cf142d3710e0f61c6922c5. Tests cover UTF-8 roundtrip, upsert without duplicate, source distinction, persistent reopen, 64-bit size, stable ID, invalid input, future schema rejection and unrelated database rejection.
- 9b94be057e00c85e68158cef8fcf59e5e00035b2: CI includes independent catalog test; job execution not verified. No required status gates.
- Next: bounded catalog queries, transactions for scan batches, schema validation/migrations, optional build linkage and runtime lifecycle, then source scanning. Missing-source reconciliation must not remove tracks when a NAS is offline. Full native VDR build and hardware runtime checks remain open.
 
## Phases
| Phase | Deliverable | Status |
|---|---|---|
| MP3-0 | Rules, full source/upstream comparison, reproducible baseline builds | In progress |
| MP3-1 | Verified modern VDR build, compatibility fixes, both plugin targets | In progress |
| MP3-2 | Audio format matrix; extend only missing decoder/metadata capabilities | In progress |
| MP3-3 | Optional local SQLite catalog, schema migrations, legacy fallback | In progress |
| MP3-4 | Cancellable incremental scanner, source identity, tags, missing/removable source handling | Pending |
| MP3-5 | Native OSD artist, album, genre and track navigation | Pending |
| MP3-6 | Embedded and local artwork, optional MusicBrainz/Cover Art Archive lookups | Pending |
| MP3-7 | Library search, global playlists/favorites; preserve classic playlists | Pending |
| MP3-8 | Gapless and ReplayGain after baseline audio regression tests | Pending |
| MP3-9 | Generic versioned catalog/playback services and visibility-independent events | Pending |
| MP3-10 | Native OSD responsiveness and skin/output-plugin compatibility | Pending |
| MP3-11 | Standalone packaging and regression acceptance (Ubuntu/yaVDR, MLD) | Pending |
| MP3-12 | Optional Suite integration, Public API v1, remote backend transport and SSE | Pending |

## Acceptance principles
Build MP3 and MPlayer with default and optional dependency combinations; test native VDR without Suite first. Test playback, seeking, shuffle/repeat, playlist/config compatibility, existing services, shutdown and source removal. Library scans must not block OSD or playback, and disabling the library must preserve classic behavior. Test Unicode tags, compilations, duplicate albums, multi-disc albums, large libraries and unavailable NAS sources. Keep catalog state local and authoritative; personal Suite state is separate. No direct SQLite access by remote clients.

Record exact source revisions, build commands, results and hardware/runtime limitations. Do not mark phases done based only on source inspection.
