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
 
## Progress: catalog navigation and scanner core (2026-11-28)
- 942ee58d39556f553091117f4ae7e90fc6e07845 / 8e8eb921bd8561acfbfff80e199c445d33f48f3e: bounded track queries, deterministic pagination, exact source/artist/album/genre filters, literal substring search with bound parameters, atomic batches (max 512). Failed batches roll back; empty scans never delete rows.
- 1a486a3994d104696b97cfaef2eca7acb946270b / c46749c409e7802a73c392b8b03a85ecaafb441f / 9529176d01fc4deb201bceb3ded1f4eaa7b72300: grouped artists, albums and genres with track counts; album grouping by source, album and effective album artist (album artist tag preferred, artist fallback); exact drilldown. Same-name releases with same artist/source still require release identity work. Untagged tracks remain in all-tracks listing; Unicode case-folding and search indexing are still pending.
- 14c4de36f7498d877448f9dc54da1dc2f4d94da9 / 2a566f45e8b7ee22da1623df270b87d201e7bc11: standalone Linux directory traversal with cooperative cancellation, bounded recursion, no symlink traversal, file-change check and 128-track write batches. No destructive reconciliation: unavailable, cancelled and failed scans preserve catalog rows; completed earlier batches remain on cancellation. Metadata probe is injected; tests use synthetic metadata, not audio decoding. No VDR worker lifecycle, incremental skip, mount identity validation, or safe deletion implemented yet. Blocking filesystem/metadata operations are not interruptible by this cooperative cancellation; probe uses a path and is not an adversarial filesystem sandbox.
- Exact local builds (SQLite 3.46.1): `g++ -std=c++11 -Wall -Wextra -Werror -pedantic music-library-test.c -lsqlite3 -o test && ./test` -> `music library smoke test passed`; same flags for music-scanner-test.c -> `music scanner smoke test passed`. Git blob hashes matched remote: catalog header 700673e2be5ba560dcf4496b0ebe9ceaa297708a; test 4b16081f553a44da21e2f7f3cfcf6064e8f22fd0; scanner header 2ef8ff0697df06888a74fe33ce0b01d6e8efe186; test 3e1649db78281a2fcfe882b3fa1f1c45372e2bbe.
- cd8eea559125121e072b882912240f9a610dd08c: scanner test added to standalone CI job. CI logs not available via current connector, full VDR build still unverified.
- Next: optional build linkage, worker lifecycle and actual decoder/metadata adapter with source identity checks, incremental change detection and read-only OSD access; verify native VDR builds and playback before claiming integration.
 
## Progress: experimental native scan lifecycle (2026-11-28)
- a6e721b2481d9a23824220bac8a199706301e386 / c5fefeb180fafc24971f421044003fda03fafecd: single-job C++11 worker with cooperative cancel, join, state snapshot, restart and exception handling. Local command `g++ -std=c++11 -Wall -Wextra -Werror -pedantic -pthread music-worker-test.c -o test && ./test` returned `music worker smoke test passed`. Local git hash-object matches remote blobs 8abadc808491452d961d9605419163bf66e16731 and 2dc5397bb7b8b805609464e0cbf588d98909ed11.
- 6a165f6b6b9a23593e3ae134f28bde840d120b2e / 5846ed441427e81441fde7f90a4d339301d1fd4d: local-only decoder selection for catalog probes, including rejection of cached stream decoder types. The normal playback selection order is unchanged.
- f9ad70fc0740b04df1508a2a186c3f4eae49a8d8 / 714b3e03becfe23f0366470b4e75f6dbe8040528: experimental opt-in native integration via WITH_MUSIC_LIBRARY=1 and --library-db=FILE. Manual SVDRP LIBSCAN/LIBSTATUS/LIBCANCEL; no automatic scan or periodic client polling. Worker stops before InfoCache teardown. Reads configured non-mountable sources and source include patterns; local decoders supply title, artist, album, year, duration. Additional tags, incremental skip and OSD are still pending. No CDFS/stream probing or mount operations intended. Source pointers refer to definitions loaded once and retained until shutdown. UTF-8 VDR locale required. Worker cancellation is cooperative and Stop joins, so blocked NAS calls may delay shutdown. Do not enable on production until tested. Classic mode remains default with no SQLite link dependency.
- b8c83a81e3a4b1fd3506be025976032265c84c76: CI adds optional library build and worker smoke test. 1a9ff2907e2ad253862410ab21aba4cd02d13be6 documents activation and limitations.
- Environment checked again: g++ and SQLite 3.46.1 available; /usr/include/vdr/config.h missing; sndfile pkg-config not available; git ls-remote cannot resolve github.com. No full VDR build, native scan execution or CI job logs verified in this step.
- Next: native compile/scan validation, synchronization/lifetime review (including slow or unavailable sources), reliable file identity and incremental change detection, richer tag extraction, read-only query path and native OSD navigation. No phase marked complete.
 
## Progress: incremental catalog scans (2026-11-28)
- 299fe6d3923ea1c860d3b64c07951a48e5b128a0: transactional catalog schema migration v1 -> v2 adds a fingerprint field. Unknown fingerprints are rechecked; existing IDs and metadata remain intact.
- 8b7bf1f288f97aa38da17ea0795dd91215a005cb / 9633185225640972f6aab21ecc31485dee358a0a: skip unchanged tracks using device/inode, size, nanosecond mtime/ctime and metadata probe revision; optional full scan bypass. This is not a content hash, a mount identity guarantee or a destructive reconciliation mechanism.
- b4a82a11f1cf14125cdaaa64a68eea54c19f9605: native LIBSCAN is incremental by default; LIBSCAN FULL bypasses the catalog fingerprint check (the original decoder cache may still be reused). Probe revision includes configured include patterns and compiled decoder options. Future changes to metadata extraction must bump its revision. Status counts indexed and unchanged tracks separately.
- 9ef379482442480836e4647425108800060a7d9f / 3b6fae5a10ba3178b4c19ad3949cbbd2edd47e51: C++ regression tests added for unchanged tracks, forced scan, same-size edits with subsecond timestamp change, probe revision changes and v1 migration/stable IDs. New C++ tests are not verified in this step.
- Actual local SQL-only check (Python sqlite3, SQLite 3.46.1): applied the v1 schema and v2 ALTER TABLE in a transaction, queried the new fingerprint, executed the new upsert and verified that original track ID 42 survived. Result PASS. This does not exercise the C++ scanner or native plugin. Local g++ and SQLite are available; VDR headers are absent and git ls-remote fails DNS. No current CI job results verified.
- 1151f5d5f5872fd06166e6d3594ae89d23a9b8c0: README updated for migration and scan commands.
- Next: compile and run exact C++ regression tests, verify full native build and scanner execution, richer metadata tags, read-only query path and OSD integration. All phases remain open.
 
## Phases
| Phase | Deliverable | Status |
|---|---|---|
| MP3-0 | Rules, full source/upstream comparison, reproducible baseline builds | In progress |
| MP3-1 | Verified modern VDR build, compatibility fixes, both plugin targets | In progress |
| MP3-2 | Audio format matrix; extend only missing decoder/metadata capabilities | In progress |
| MP3-3 | Optional local SQLite catalog, schema migrations, legacy fallback | In progress |
| MP3-4 | Cancellable incremental scanner, source identity, tags, missing/removable source handling | In progress |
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
