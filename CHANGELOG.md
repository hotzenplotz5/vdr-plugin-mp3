# Changelog

Chronological development history of this fork, newest changes first. Times are UTC. Entries describe committed changes, not necessarily released or fully runtime-tested features. See [ROADMAP.md](ROADMAP.md) for validation evidence and open tasks, [README](README) for usage, and [HISTORY](HISTORY) for the original upstream release history.

## Unreleased — since upstream 0.10.5

- 2026-12-15: add libavformat/libavcodec to both Ubuntu development package templates, verify generated direct dependencies on MP3 only and preserve minimal/no-AV build. Format candidate [5bb8d74](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5bb8d74b19fe58ba7ef594308ba5215877f678f4); package CI pending.

- 2026-12-15: extend optional local FFmpeg fallback/catalog to WMA and APE; generated raw AAC and WMA v1/v2 PCM comparison tests. WMA Pro/Lossless and APE independent fixture verification pending. AAC/ALAC reference tests passed on [d5f4333](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d5f4333f7dd64863cd1db30c93e6ca15aa72dc2f).

- 2026-12-15: retain matching AVF cache metadata/normalization and exercise native sample-exact ALAC album transition through the existing catalog and output device; CI pending.

- 2026-12-15: optional local AAC/ALAC fallback via libavformat/libavcodec, distinct decoder cache ID, catalog extension and worker reader; preserve existing decoder preference and native PCM path. Compiled CLI PCM comparison and ALAC seek regression added; CI/native/package verification pending.

- 2026-12-15: add real native VDR 24-bit FLAC/PES byte-hash and exact-duration regression for the device-negotiated LPCM candidate ([a4cf3cf](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/a4cf3cf0b95d8abcc115cd06c0745dae45d9df6b)). CI pending.

- 2026-12-15: VAAPI.6 opt-in-by-device 24-bit DVD LPCM producer; exact paired-sample packing, legacy S16 fallback and single-frame S16 odd remainder. FFmpeg decoder regression added; paired/native and hardware verification pending.

- 2026-12-15: VAAPI.6 package the filtered audio path in the existing Ubuntu/yaVDR development builds; add libswresample-dev/libavutil-dev and verify ELF and generated runtime dependencies on MP3 only. Compiled resampler tests passed at [fefded0](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/fefded0f07c80d1e2192b6ce25583c3f989195cf); package CI pending, no publication.

- 2026-12-15: VAAPI.6 optional band-limited native resampling ([d27e7d1](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d27e7d1c9a34612f24bc8eda585ce63aced87fd2), [8bc63eb](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8bc63ebc86891bca5b8b5a668619e0f8be82da18)). Auto-detect libswresample >= 4 and libavutil at build time; keep equal-rate bypass and linear fallback, existing PCM precision, decoder, ReplayGain and gapless owner. Exact-count/short-stream/spectral and existing native CI coverage extended. Package dependencies unchanged, compiled CI and hardware pending.

- 2026-12-09 real yaVDR acceptance: paired MP3 fb81421 and SuiteBridge e6875ea built/installed against VDR ABI 14, local SuiteBridge control-plane regression passed, VDR and daemon active. Exact track 4890: TrackSource 10.6 ms and TrackAudio 10.5 ms, both Result=0 Reply=900 CatalogStatus=0 Rows=1 LocalSource=True, versus previous DeadlineExpired at 1002.0/1002.3 ms. This confirms the tested native source lookup deadline is resolved, not full browser playback, actual ReplayGain tag presence, concurrent workload or full MUSIC-PERF acceptance. MP3 CI 48280583404 completed success; Suite exact-head hosted CI not observed. Browser playback and native playback continuity remain open.

- 2026-12-09: MUSIC-PERF.5: optional direct exact audio-source/ReplayGain submit avoids MainThreadHook using existing catalog worker and configured local source snapshot. Legacy service and source-free metadata submit unchanged. Native regression extended; CI and hardware verification pending.

- 2026-12-05: MUSIC-PERF.2/4: reuse the dedicated artwork reader and exact primary-key statement without holding a read transaction; revalidate database identity and reopen on replacement/removal. Existing worker and ABI unchanged. Source lifecycle regression added, CI pending.

- 2026-12-05: MUSIC-PERF.4: resolve representative artwork only for selected random album groups on indexed schema v6. Keep exact grouping/filter/sample semantics and the legacy schema plan. Existing 100k performance fixture extended, isolated SQL comparison recorded; native CI pending.

- 2026-12-05: MUSIC-PERF.4: native artwork reads project only id/source/path using the existing primary key and query worker. Preserve missing-source behavior, service identity and source checks. Existing query regression extended; CI pending.

- 2026-12-05: fix conflicting local PNG identifier in the embedded artwork restart regression; no assertion removed. CI 47519370348 catalog compilation failed; rerun pending.

- 2026-12-05: MUSIC-PERF.3: extend the same prepared PNG cache to embedded TagLib covers with audio-file generation invalidation and unchanged source precedence. Existing real-codec artwork fixtures test worker restart and tag modification. CI pending.

- 2026-12-05: retain the existing C++11 standalone test/build contract for the new native catalog cache code. CI pending.

- 2026-12-05: MUSIC-PERF.3: persist full-quality prepared local sidecar PNGs under the existing --icache root in the native render worker; validated generations, exact record identity, payload checksum and atomic writes, bounded eviction. New-worker reuse/invalidation regression added; embedded/online/scan preparation and CI remain open.

- 2026-12-05: MUSIC-PERF.4: prepare the indexed representative artwork track lookup once per album page rather than once per result; keep exact source/path and the active group read snapshot. Sorted/random filtered regression added. CI pending.

- 2026-12-05: MUSIC-PERF.2: reuse prepared 512px PNGs for unchanged local sidecars in the existing bounded native catalog artwork LRU; retain ordered track/album/artist/background resolution and exact-byte fallback. Regression covers shared album sidecars and changed/higher-priority sources. CI and real timing pending; not yet persistent.

- 2026-12-05: optional ordered metadata-only history batch (up to 12 track IDs, one SQLite query), sharing the existing catalog worker and direct take/cancel. No database schema, native playback or OSD change. Native regression added; CI and host latency acceptance pending.

- 2026-12-05: restore original 512px Lanczos catalog cover quality at maintainer request; lossless PNG, no size/quality reduction as a performance workaround. Keep direct read transport and exact-byte render cache. Implementation 3f9bc891; validation pending.

- 2026-12-05: external catalog artwork read submit/take/cancel uses the existing query/render workers without the three main-thread handoffs, preserving the old callback interface and configured non-mounting source roots. Native playback remains unchanged. Implementation f21825c8; regression and live timings pending.

- 2026-12-05: external catalog artwork no longer performs synchronous online cover acquisition on its native worker (the remote deadline of eight seconds exceeded the SuiteBridge seven-second deadline). Keep local and already cached online cover support; use compact 320px PNGs and a bounded multi-entry exact-source render cache. Native replay and native preview behavior unchanged. Implementation [805699f4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/805699f4df736df2b414d8f81286afb3b74df4b0); new native regression and real Home timings not yet confirmed.

- 2026-12-05: add optional nonblocking read-only catalog submit/take/cancel services sharing the existing catalog worker. Metadata consumers no longer require two VDR main-thread callbacks; legacy service broadcasts, native source resolution, playback and OSD remain unchanged. Candidate build and integration acceptance pending.

- 2026-12-04: add non-gating Noble/Resolute Seahawk VDR 2.8.4 ABI package jobs alongside the existing 2.8.3 package jobs (commit [bc300f1](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/bc300f1334c157ab6e598c4a4f28727b0237366d)). The isolated build uses the matching `vdr-dev` and verifies the native MP3/MPlayer packages; CI results pending and no PPA upload or production installation.

- 2026-12-03: align Seahawk package CI with the requested 2.8.3 target and exercise the committed native Debian source layout; retain explicit 2.8.4 selection and existing standalone tests. CI pending.

- 2026-12-03: add an exact metadata-only TRACK_HISTORY native catalog query for clients' own listening projections, preserving native album source alias and effective artist without exposing file paths. Existing ABI layouts unchanged; regression extended, CI pending.

- 2026-12-03: adopt the exported yaVDR Debian packaging for direct Launchpad daily builds on master; preserve both binary packages and native defaults outside Debian builds. Source preparation reuses committed packaging; target 2.8.3 build and publication pending.

- 2026-12-03: opt-in native genre-filtered artist/album groups and random album samples through the existing catalog worker; preserve exact album identities and ABI layouts. Standalone regression extended; CI pending.

- 2026-12-03: additive exact TRACK_AUDIO catalog query with native ReplayGain/R128 metadata and explicit presence flags; same async reader, source validation and v1 struct layout. Unit regression covers signed/zero/missing values. CI pending.

- 2026-12-03: prepare complete root Debian packaging for the maintainer's Launchpad daily archive using the existing digest-pinned yaVDR template and source preparation; no changes to native runtime or release version. Export CI pending; no Launchpad recipe is ready yet.

- 2026-12-02: opt-in exact native track-ID lookup in the existing asynchronous catalog query service. Reuses the indexed native track query, retains v1 ABI layout and does not change native playback or open files. Standalone adapter regression added; CI pending.

- 2026-12-02: native queue/lyrics fixture main-thread dispatch correction ([dd8555c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/dd8555c233c626d44a7a64966e032d4396db71ff)). CI [46826411386](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46826411386) on `dd8555c233c626d44a7a64966e032d4396db71ff` passed 15/15 jobs. Actual [native VDR 2.8.4 log](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46826411386/job/143272481193) confirms paged queue readback and stable revision, on-demand timed lyrics without OSD, and exact album playback and append to paused queue. Physical VDR and Suite integration acceptance remain separate.

- 2026-12-02: current-track paged lyrics for external clients using the native on-demand worker, existing lyrics preferences and completion event. No OSD dependency or additional worker. Native CI verified as above.

- 2026-12-02: native bounded queue pages through MP3-QueuePage-v1, with queue revision, selected row, catalog IDs and display metadata, no file paths. Native CI verified as above.

- 2026-12-02: native play/append by exact opaque album identity (MP3_CAP_ALBUM_ALIAS_PLAY); resolve on the existing play worker, retain legacy playback and queue admission semantics. CI pending.

- 2026-12-02: opt-in stable native album source alias, exact album track expansion through the existing query worker and indexed source keys, independent of artwork track IDs. No schema or ABI layout change. CI pending.

- 2026-12-01: optionally return the existing native album cover candidate's track ID through the catalog ABI (MP3_CAP_ALBUM_ARTWORK_ID); reuse the exact indexed source/path lookup and existing artwork service. Legacy rows and structure sizes remain unchanged. CI pending.

- 2026-12-01: expose native artist-filtered album grouping to external catalog clients via MP3_CAP_FILTERED_ALBUMS, preserving full release counts and v1 struct sizes; extend the existing query regression to cover ServiceCatalog. CI verification pending.

### 2026-12-01 — Album browser track count

- Maintainer confirmed MP3-13.12 physical cover browsing and described the result as close to perfect. Requested selected album track count. [7142cf3](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/7142cf310b5c8e5afffeffee5c368a4778ba74d7) displays the existing catalog group count below the cover and artist, reserves one extra text row, and adds native draw-text checks for one- and two-track albums and Stop restoration. No extra query, dependency, schema, service ABI or version change. CI [46703180084](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46703180084) passed 15/15 on preceding revision 622e53b0a2b2149b33eb99eaa529402a4ed6ec2e; native job 142842023941 confirms identical capsule masks, distinct artist album cover pixels, track-list Back and dedicated Stop context, SD/HD/FHD layouts. Track-count-specific CI and physical acceptance pending.

### 2026-12-01 — Unified transport controls, Stop return and native album covers

- MP3-13.11 CI [46696122372](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46696122372) completed 15/15 on 87210ef28e48991c976e9e6cae72e1f87fafb8c5. Maintainer's physical TV photo confirmed the new lyrics player presentation and requested the same capsule style for both rows, Stop back to the library, and visible album covers while browsing. No physical acceptance of the follow-up changes yet.
- [1fdd353](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1fdd3535bc92a94337b290ed1ef7ff9edb371578): A — all twelve controls share the secondary capsule renderer, dimensions and focus; no enlarged Play/Pause. Native framebuffer assertions now require identical capsule masks and transparent corners, cyan focus and separate mint active colors.
- [1c9d46b](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1c9d46b2ab1eee0ac183bdfcb0f3490f98ee5d75): B — modern Stop queues the native library return and stops asynchronously; restore selected group/track identity, page and parent history from in-memory context. Legacy and service Stop semantics retained. Native tests additionally require the album selection after Stop.
- [bf0646e](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/bf0646e0ba242c48f8b1108dbd292b668e29b9fe), [3e482e8](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/3e482e8e3d7bf6a915cb7b101bcd52b7fde0638f), [2cb78e0](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/2cb78e020b0009e136dc57fdf7fff4274c53e0f0): C — reuse existing query and artwork workers for a native top-level TrueColor focused album browser independent of Skin Designer. Artist filtering preserves whole releases. One 512x512 BGRA image per focus, separate cache format, cancellation and missing-art fallback. Albums/artist open the browser in modern mode; OK tracks, Blue whole album, 0 text list/artist tracks, Back history, Stop restores cover selection. No new dependencies, branch, version or production install. VDR 2.6-compatible DrawImage and status APIs; new German labels. Tests exercise bounded pixel conversion/cache isolation, artist queries and actual fixture red cover pixels before playback and after Stop in all three sizes. New runtime CI and physical appearance pending. Focused preview is not a multi-cover grid.

- Initial cover-browser build on 3e482e8 used newer VDR APIs; actual failed build job [142837384767](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46701887743/job/142837384767) reports missing DrawScaledImage and older status callback signatures. Fixed on 2cb78e0 using the existing DrawImage and compatible status calls. On documentation revision 64c086c55b6c9849ef0e928f55f174c853d17f03, [CI 46702475621](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46702475621) actual catalog job 142839490798 confirms artist query worker and native BGRA conversion/cache isolation/missing cover PASS; VDR 2.6.0 library build 142839491386 and VDR 2.8.4 library build 142839491465 succeeded. Full native run pending.
- [37c8c51](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/37c8c51b61f16e422a77843e46352d688167b636): extend the existing native regression with two real albums of the same artist, independently colored actual rendered cover pixels, album track-list Back restoring selection, and dedicated Stop restoring the artist album browser. Export actual native album-browser PNGs from the test sink in SD, HD and Full HD to the existing artifact, without removing replay PNGs or tests. [CI 46703003270](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46703003270) pending at documentation time. No claim of physical or full native acceptance.

### 2026-12-01 — MP3-13.11 visual redesign

- MP3-13.10 baseline: [b84f8a76ead35324877647f5329f7d741ad0d052](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/b84f8a76ead35324877647f5329f7d741ad0d052), CI [46623070305](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46623070305) 15/15 success, native job 142557573216 confirms all twelve graphical controls, stable focus, timed/plain lyrics, library return and disabled lyrics focus at 720x576, 1280x720 and 1920x1080. Actual [framebuffer previews](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46623070305/artifacts/15474718710). Maintainer installed 0.10.5+git20261201100524.b84f8a76ead3-1~resolute1 on VDR 2.8.3, ABI 14, service active and confirmed all navigation works on the physical TV; requested a more contemporary appearance.
- MP3-13.11 visual redesign: [a78f6ed](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/a78f6ed004d9359e808c5c51f9483d55b4abd312), [d026bc4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d026bc46c1f7639df4176335f6a6f7700bd59132), [7f1fef3](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/7f1fef38bc53ac4129adaa249204d0c4a7631f01). Native TrueColor icon transport row, circular primary Play/Pause, cyan focus ring, rounded active/inactive pills and space-aware pictograms, explicit DejaVu Sans regular/bold font request and measured title hierarchy, metadata in lyrics view where space permits, position marker and extra cover clearance. Full HD artwork 550px, HD 366px, SD 248px; rounded alpha mask, soft drop shadow and revised ambient color treatment in existing asynchronous FFmpeg worker, black background option preserved. No new dependency, decoder, key dispatch, focus grid, activation, lyric timing, library or classic playback change. Transport captions and existing order retained for usability. Tests retain every existing assertion, adapt geometry to new artwork, observe the new focus color and add actual BGRA framebuffer color/transparent spacing assertions. Local FFmpeg synthetic non-square input probe: all six SD/HD/FHD ambient/plain filters encoded MPEG-2 at expected dimensions, including final alpha mask and shadow (0.25–0.37 seconds per local sample); this is not a VDR runtime or visual acceptance result. Full new CI and actual output previews pending; approved mockup is a design reference, not a pixel-exact screenshot. No version bump, branch or production installation.

### 2026-12-01 — Native layout fixture prefetch acceptance

- CI [46616767426](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46616767426) on d0ed5fa0111c25412ea49b861033449efe03b09f and [46616690717](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46616690717) on 5d4d93c3fe3e1448f7f0226d590e8161686e9a7f: both native logs confirm complete twelve-action graphical cursor acceptance, timed lyrics, manual plain lyrics scroll, stable focus, library return, actual Full HD PNG, native next catalog decoder prefetch, and SD geometry/disabled lyric focus PASS (720x576, area 58,64 624x466, progress y=390). Both then fail the common end-of-run assertion "next decoder was not prepared in time" in SD layout-only fixture: it stops the first track before exercising Next, so cannot log consuming the prefetched decoder. [dc82be5](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/dc82be5f79c086b3b784f685997ba5e284cf2de9) adds real cursor Next at each resolution with queue/decoder identity and focus checks before Stop; retains the original prefetch assertion and all layout tests. [Actual Full HD and SD previews](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46616767426/artifacts/15471168789). New CI, HD and additional Full HD resolution acceptance pending. No production code change, test relaxation, new branch, version or installation.

### 2026-12-01 — Native aligned playback clock observation

- CI [46613748059](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46613748059) on 1c8c632ac8001b61d3ee5e3c6a7e0e13b3b9f8bb: 14/15 success; native job [142525326323](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46613748059/job/142525326323) passed categorized setup and actual Full HD PNG export, then timed out at graphical previous/restart (CLEARS not increased). The observer stored both elapsed and total at identical raw (y,x) despite different DrawText alignment; the right-aligned duration overwrote elapsed. Confirmed by VDR 2.8.4 cPixmapMemory::DrawText and plugin DrawModern source. [5d4d93c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5d4d93c3fe3e1448f7f0226d590e8161686e9a7f) records aligned text origins, requires both clocks, bounds restart/rewind preconditions away from track end, retains device-clear checks and adds same-track restart and backward/forward clock assertions. This fixes a proven test observation defect; whether it fully explains the restart failure remains to be verified by native CI. No production playback change, skipped check, timeout increase, version bump or installation. Remaining transport, plain lyric scroll and native resolution tests still pending.

### 2026-12-01 — Native playback clock acceptance fix

- CI [46598598834](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46598598834) on 90928834d01adc3c32d97a95a37558217a2a5287 completed 14/15 successful jobs. Native job 142473832139 confirms categorized setup PASS and actual transparent 1920x1080 replay framebuffer exported; all preceding interaction assertions (pause/resume, timed cue advancement, cover expiry/reveal, library continuity, repeat/shuffle, player return) reached completion. Actual [PNG artifact](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46598598834/artifacts/15463816694) uploaded. Failure at previous restart position before invoking Previous: MP3STATE returns EventBus::Snapshot position recorded at Mode/Track/Seek, not continuous playhead. [f5b8795](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/f5b8795f68d0c3657d30d8906442db89622c3dc1) checks the real rendered elapsed clock for restart, rewind and advancing progress instead; retains output-clear and focus assertions, no production service changes or timeout relaxation. Previous/seek/Next/plain lyric/Stop and additional native resolution fixtures remain unconfirmed; new CI pending.

### 2026-12-01 — native replay resolution acceptance

- [b4f5189](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/b4f5189a6f107d7ce1acfc58010eec90c215678c), [775501e](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/775501e983b5c143c27939dc5817af3f41965995), [dec9767](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/dec976704a2ce815cf9d01690d868e1ba6e2a65e), [d71767f](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d71767fb0657555d789224e22996a67e203da601): add independent native SD, HD and Full HD layout checks, assert progress below cover, panel inside output bounds, actual painted/transparent framebuffer pixels, disabled Lyrics cell skipped by cursor, and decoder track handover after Next. Retain the complete modern interaction regression and publish per-resolution previews in its existing CI job. New runtime results pending.

### 2026-12-01 — MP3-13.10 measured replay font fitting

- [f59a446](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/f59a446af23936dd911c0eba50f66e18a33c3504): fit actual FreeType line metrics to the metadata and cover-safe progress budget; shrink font when nominal size does not fit, rather than immediately selecting the classic fallback. Debug messages identify geometry, font or TrueColor rejection and successful panel creation. Previous CI confirms setup navigation PASS; modern OSD remains red until new run verifies the fix. No test assertion removed or timeout increased.

### 2026-12-01 — MP3-13.10 full-width replay and navigation

- [19623ae](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/19623ae243dc404698f08232a317d97e08fe7ac8): consume modern cursor/OK events even during OSD transitions, suppress releases and repeated OK, reveal hidden cover controls before activation. [5ff9c30](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5ff9c30c738d0b01c7e7bca6a00d14e8d7d9fd25), [0c4b4d9](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/0c4b4d99c88d07e01cbe4b279a3391502273ede2), [1d906b3](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1d906b36a3c72c2f2d8c1b42a6122c82f1915ca4): 600px Full HD cover and proportional HD/SD geometry, independent metadata column, full-width progress and two transport/action rows, separate light focus and mint active indicator, safe-area budget prevents overlap. TrueColor required for full-width transparency; native action menu remains fallback. [aba7af1](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/aba7af1051337d27b4cd2659328286fc7fed04ad): cursor-only plain lyric scrolling focus.
- [49732d8](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/49732d84a0f30b9fd4e2f8b07253d0f1d251bac5): verify all four Back transitions in VDR's actual setup hierarchy instead of leaving the VDR main menu open. [1dce537](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1dce5372cae2013b1dbc0b8464e2e88b501e5b5f), [fbd1a8e](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/fbd1a8e7559cc5f3ca8bf90b1125ca663a41ab09), [1685ebe](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1685ebe1afed56d44cde484c561322ba7fa6842f): adapt native observer, extend HITK action/focus checks and manual lyric scrolling. [75fe4cb](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/75fe4cb1013bd25bd4f67ee87a4e83648817d397), [780eea4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/780eea48b65229ed96b166e6e55cacf83bd072d6), [569d08d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/569d08d9177fe2b8b2bab1868c038300720501f6): native test PNG composed from rendered VDR memory pixmaps and actual MPEG still; CI publishes preview. New CI and hardware verification pending; no release version change.

### 2026-12-01 — graphical playback controls

- [dd3997f](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/dd3997ff23712cf24953cc22a886db28c72a519a): integrate twelve focusable graphical transport/view/library/repeat/shuffle actions into the native replay OSD, with primitive transport icons, cursor focus, OK activation, eight-second auto-hide in cover view, and VDR menu fallback if the graphical area is unavailable. Preserve legacy album menu behavior outside modern mode and existing dedicated transport/color/Info shortcuts. [8c34ead](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8c34eadd13072a8b2b26d3bd825e9960d6e85742), [ab001c0](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/ab001c08c8b9869f7cd82bac3e4efb6d15a72557): native graphical focus, pause/resume, next, stop, lyrics, and library-return regression; qualify fallback action IDs. Standalone focus logic passed 504 cases; full CI and physical display validation pending.

### 2026-12-01 — native playback navigation

- [661b617](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/661b61782952ef03d7e33eda8625ee655ad9c8bb): successful catalog play actions close the complete native selection menu in modern playback (classic respects KeepSelect); OK opens a real cursor-selectable playback menu with views, music library and return, Back opens the library without terminating the modern player. Resume the selected view after menu teardown; retain Info shortcut and legacy transport keys. [54ed136](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/54ed1360fe80601da0f4d11ff7289078ff2b985c), [46d6a92](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/46d6a92b670d03a2f7b1997861fab66e213938d5): native test starts an album using actual OSD, checks cursor choices, continuous playback, cue progression, and return; improve OSD observer to retain same-row labels and report panel/menu/still state on timeout. CI pending.

### 2026-11-30 — visible synchronized lyrics and view hint

- [396c2fa](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/396c2fa764a9c6b5f2aba75d810d3807eff0f538): after physical Full HD acceptance of all three modern layouts, distinguish timed/plain lyric results in the source label, render active timed rows in bold mint with a larger marker, dim surrounding timed rows, keep plain text readable and manually scrollable. Measure both font faces for stable wrapping. Add translated Info view-switch hint to the modern footer and a five-second separate OSD in cover-only view. [c0a2542](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/c0a254297edd5df0badb212ec2e76ca2c7387e75): adapt old online setup fixture to grouped menus, verify real timed-cue highlight changes and hint expiry in existing native regression. New CI pending.

### 2026-11-30 — modern replay visual polish

- [3e700a1](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/3e700a1ed9dc1ec8402692713618d57644652f1b): fix missing explicit functional/vector/algorithm includes in classic/minimal setup builds after CI failure. [04ccf81](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/04ccf81283728a8598e394e6b362f35284b5e710): prefer 32-bit transparent native replay OSD, retain indexed black fallback, scale regular sans fonts and margins to safe area, wrap title over two lines and ellipsize by measured UTF-8 width, add active lyric accent and thinner progress bar. Darken only the blurred modern ambient video; centered cover behavior unchanged. [43c14ea](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/43c14ea97dc443729235b8ea3b64c368d0e3bedd): memory-backed native TrueColor OSD fixture checks actual drawing calls and Info cycle. Local FFmpeg filter test passed SD/HD/Full HD; new CI and physical acceptance pending.

### 2026-11-30 — categorized native plugin setup

- [a5a3236](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/a5a3236c8f46560cc8db65928254f2c912f4754e): replace the flat MP3 settings list with native playback, display, music library/navigation, lyrics, online services, classic playback and advanced categories. Each page edits a private copy; OK applies, Back cancels. Retain all setup.conf keys/values, conditional build support and cover-cache maintenance. [8c58d19](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8c58d19a0faae836d33e3c985017d831f5fb25de): actual native SVDRP setup navigation and save/cancel/reopen regression added. New CI pending.

### 2026-11-30 — native Info key dispatch and setup clarity

- [6296199](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/6296199ad341c773c3c2938f300b99b4d8971ba8): handle the real VDR Info key through cControl::GetInfo after VDR hides replay OSD, rather than relying solely on ProcessKey. Native SVDRP artwork-cycle regression added; CI pending. Actual yaVDR 2.8.3 package build/installation and LRCLIB display confirmed by maintainer; complete hardware acceptance remains open.
- [22f4287](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/22f4287f0d1065a5c36549596f4894bc7dd9b03b): label legacy renderer and info rotation explicitly; replace numeric 1–3 choices with descriptive translated choices while keeping stored DisplayMode values compatible.

### 2026-11-30 — experimental native LRCLIB opt-in

- [b618973](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/b618973cfd8a0e1b552e21b64f92fb16f6ebdb5d), [09ea8fd](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/09ea8fd1bf931264313f74e74ff6bff006a9f06d): opt-in local-first LRCLIB fallback in existing online-metadata build; native setup default off, visible lyrics only, source label, cancellation and RAM cache clearing on opt-out/session end. Global online switch respected. No persistent lyric storage or export. Integration fixtures added; new CI pending. Prior transport/cache CI 15/15 passed.

### 2026-11-30 — experimental LRCLIB transport foundation

- [eca5a8b](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/eca5a8b06dedab1e0bd400c6ef9938d02ba51b50): isolated fixed-host TLS transport, bounded response and timeouts, cancellation, provider cooldown honoring Retry-After, strict JSON/confirmed 404 handling, and bounded ephemeral session cache. Synthetic cache and loopback TLS fixtures added; new CI pending. No runtime online lookup, persistent lyric storage or new runtime dependency. Previous SYLT and LRCLIB parser CI 15/15 passed.

### 2026-11-30 — embedded ID3 lyrics and LRCLIB preparation

- [8a4f9b6](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8a4f9b63daeb40c1240072096c149a6f7a8e9443): read-only MPEG ID3v2 SYLT (absolute milliseconds) and USLT support; reject ambiguous synchronized frames and unsupported frame-count timing. Generated fixture tests, no changes to original tracks.
- [a08b12a](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/a08b12ae6614ecb23b1680897d8cdfa2cd40fc19): isolated offline LRCLIB signature and JSON validation, synthetic tests; provider/API and rights review recorded. No online requests or new runtime dependency, online integration remains pending. New CI pending.

### 2026-11-30 — replay metadata and wrapped lyrics

- [88c2a60](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/88c2a6014e0e472ebf3e1c5e4aacda02bc225cf8): modern replay adds catalog genre/disc/track, recognized file extension, decoder channels, and queue-derived known next track without database reads. Configurable audio and next-track details with German labels. New build/runtime validation pending.
- [4937009](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/493700906a8f3292f0dfb67496511767729ee6c5): UTF-8 word wrapping, timed cue highlighting across visual rows and manual visual-row scrolling for plain lyrics. Tests added. Prior local-lyrics baseline and package CI completed successfully; physical acceptance pending.

### 2026-11-30 — experimental three-way replay view

- [92c207c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/92c207c91384400188a691ff23999ee6a8fdd219), [940f559](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/940f55930ee8bb2bdd4a1ab628821581ee8c90b5): Info cycles Now Playing, local lyrics and centered cover; optional native default/remembered view, German labels, existing OK behavior. Worker completion wakes player via lifetime-safe callback; static artwork changes only on relevant presentation/track changes. View/callback regression tests added. Native active-view, pause and hardware verification pending. Previous local lyric worker tests passed.

### 2026-11-30 — experimental on-demand local lyrics

- [81b6129](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/81b6129215b1e971c263ee83ae1a8ca0957eedff), [f60aaab](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/f60aaab4ed72f87fbd98587516058aa38aa816d4): worker-owned LRC/TXT and optional generic TagLib text lookup, bounded input, cancellation and stale result protection. Info opens/closes lyrics in modern catalog replay, channel keys scroll plain text, timed cues follow in-memory position. Native setup and German translations. No online lookup or source modification. Runtime/CI for the new batch pending.
- [c754287](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/c754287e07793811f8cfec733f9da53c617f4ef6): correct version-number extraction for modern VDR header lines without trailing whitespace; add generated embedded FLAC lyrics fixture. Verification pending. Prior parser CI 15/15 passed.

### 2026-11-30 — lyrics parsing and position foundation

- [cf35857](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/cf35857b2559376ab8a2d74060ed57261493ba8e): bounded UTF-8 plain text/LRC parser, signed offsets and multiple time tags, deterministic active-line lookup and precise in-memory playback position accessor; parser tests in existing catalog CI. No local or online lyrics resolution or OSD integration yet. Prior experimental panel build CI 15/15 passed; activated panel not yet runtime-validated.

### 2026-11-30 — experimental native Now Playing

- [693d0d8](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/693d0d86e613769ef02f29f87f802b206d3edbc2), [14fc5b4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/14fc5b438225cca769589dc0827415f0edcc5d06): optional native catalog replay panel and ambient setting; keep existing centered default, playback commands and background worker. Display current basic metadata, playback progress and modes, with legacy OSD fallback. German setup translations. New native panel build and runtime verification pending. Previous static artwork tests passed in catalog job 142078868340.

### 2026-11-30 — MP3-13 Now Playing foundation

- [ffaa86c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/ffaa86c4897c1aeb3d7a107efcc52cf26ce804b1): add optional left-aligned artwork composition in SD, HD and Full HD with ambient or plain background, shared layout coordinates and presentation-aware worker cache; add regression cases to existing artwork test. Centered replay and preview requests keep their previous defaults. No native OSD integration or user-visible setting yet; tests and hardware acceptance pending. Document MP3-13 phases and preserve open cover-quality work.

### 2026-11-30 — remaining local build warnings

- [52e55ec](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/52e55ec594a41ded027cd50503832cbefd0af530): enlarge the MPlayer DVB_DEVICE integer formatting buffer from 4 to 32 bytes and set the Language header in all ten gettext catalogs. Preserve each original character encoding and all translations; no diagnostic suppression. Local Resolute build of 9f5272e confirmed the earlier repeat-key warnings are absent, but reported one format-truncation and ten missing Language warnings. Both packages built; MP3 upgraded and VDR restarted successfully. Corrected build validation pending.

### 2026-11-30 — automatic missing covers

- [e8d2081](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/e8d2081818fec065f41debdd3a61c06045b8a6da), [66d542a](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/66d542a50840f70a5b97b22a0030fd653c6e763f): additional opt-in AutoCoverDownload for missing cover identification during native catalog playback. Reuse existing worker, file-evidence validation, exact album matcher, manual-assignment protection, rate limiter, enrichment and CAA cache. Bounded album cooldown; no automatic preview/search, scanner traffic or tag rewrite. Unit cooldown regression added; CI and live automatic download acceptance pending. High-resolution variants, local-cover quality upgrades and bulk scan enrichment remain open.
- Physical acceptance: user built and installed fb4f21ae3768 against VDR 2.8.3 on yaVDR and confirmed that the previously missing cover is now visible on vaapivideo 1.10.1. Source JPEG 400x400, user reports pixelation. Baseline runs 46467525405 (4104b6b) and 46467643467 (fb4f21a) completed successfully.

### 2026-11-30 — replay key compiler warnings

- [66d602d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/66d602d6e73c9ee676cb7a3dc568ce8a31d764b3): dispatch combined VDR repeat-key codes as integers in MP3 and MPlayer replay controls, preserving all case values, flag semantics and existing actions. Removes enum-switch warning cause without suppressing diagnostics. Build validation pending.

### 2026-11-30 — physical cover compatibility

- [4104b6b](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4104b6baea2282440233b0abdb7d2124befa259b): wrap catalog MPEG-2 still images in bounded video PES on the existing worker, matching VDR StillPicture's PES/TS contract. Raw ES was incompatible with vaapivideo 1.10.1. Preserve classic image path and PNG previews; add packet boundary/payload regression and require valid PES at the native artwork sink. CI and physical retest pending.
- Physical yaVDR 2.8.3 local build/install, 5623-track scan and audio playback confirmed by user. Local cover extraction and Full HD conversion passed; display remained absent on vaapivideo before the fix.

### 2026-11-30 — extended native acceptance and package fixture

- [5517cf4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5517cf4e64c548bcda4527e77b07ad9881b9b585): seed minimal isolated VDR source/channel fixture for installed package native tests, since fresh target containers lack channels.conf. No system configuration changes. CI pending.
- Run 46424851001: both target 2.8.4 packages built, upgraded, loaded; all three database files preserved, online opt-in and ELF checks passed. Additional native runtime test failed before playback on missing channels.conf. Stock Noble passed; stock Resolute failed mirror download. Earlier stock Resolute 46424594714 passed.
- Extended 60-cycle native workload verified (46421691312, job 141858199238): 3108.7 s, RSS 22848->25152 KiB, peak 25536, threads 7->7, fds 5->5, 360 OSD observer samples median 100.7 ms max 101.7 ms. Overall workflow 14/15 due to unrelated dependency download failure. Physical output/NAS remain open.

### 2026-11-30 — MP3-11 package archive recovery and installed online acceptance

- [ca4960c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/ca4960c693f9f994fce01a05f56ca7d599ce370b): recommend ca-certificates for optional HTTPS; preserve all three nonempty SQLite test files byte-for-byte across reinstall; use existing full enriched local TLS/CAA native regression against installed target binaries, not just cover-only mode. Installed package results pending.
- [4561bb4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4561bb4134b2675728d91f78f02ecbf1c8b552e4): disposable package job HTTPS bootstrap with read-only runner CA bundle, then native container CA store; signed kernel.org Ubuntu archive mirror fallback on failed index refresh, same suites/components/keyring. Increase package job timeout to 45 minutes for connection recovery and extended native tests. Runs 46421691740 and 46421931357 each 0/4 due to archive connectivity before compilation. New build pending; no claim that mirror workaround succeeded.

- 2026-11-30 — [20d91c6](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/20d91c6651f10131f9f06c0688b4dbca92292f72): bounded apt connection retry/timeout configuration and strict index-refresh errors in disposable package jobs. Run 46421467336 failed all four jobs before checkout/build because official Ubuntu archives were unreachable over HTTP; no package compatibility result. Extended native workload requested on 4fb0997 (run 46421691312), result pending.

### 2026-11-30 — MP3-9/10 verified combined workload and package refresh

- [13e00b0](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/13e00b06e03d2cb033264d0aa51de6c2443882b0): exercise installed target 2.8.4 packages in disposable Noble/Resolute containers as vdr, using existing native disabled-library and offline cover/service tests, plus schema-v6 integrity check. Test output plugin is not shipped. CI pending.
- [9be12f5](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/9be12f53dee0fba0a4e2ec65da74d48af0de7a4d): compile both opt-in online features into existing Debian package names; libcurl/json-c build dependencies, ELF isolation and no default online arguments, installed help check. No automatic activation or package release. Existing non-gating 60-cycle soak may also be selected by an explicit [native-soak] marker on a master push.
- Combined workload verified on e180445 and acdcc1a, runs 46417709499 and 46417841028 both 15/15; native job 141844986549 six cycles 314.8 s, exact PCM each, RSS 22892->24268 KiB, peak 24276, threads 7->7, fds 5->5, 36 OSD observer samples median 100.8 ms, max 101.5 ms. Extended 60-cycle and actual field acceptance not yet verified.

### 2026-11-30 — MP3-9/10 combined native workload

- [e180445](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/e180445606d72157984e4004ca25ac5ff44b605f): six-cycle combined native album playback/OSD/catalog workload with service reads, alternating favorite edits and incremental scans during PCM delivery; exact PCM hashes and stable track identities, RSS/thread/fd snapshots and key-to-observer timings. Optional 60-cycle manual long_native_soak input, default off and non-gating; no new CI job or production changes. Combined test pending.
- Verified runs 46394582159, 46394749547, 46394828174 and 46394929181 each 15/15. Native job 141766407942 confirms seek/read/prefetch stall recovery, eight-cycle lifecycle regression (35.6 s, RSS 22100->22368 KiB, threads 5->5), shutdown after held read returns (4503.5 ms), concurrent scan/playback/refresh and both 100k OSD variants. No actual NAS or long-duration leak claim.

### 2026-11-30 — MP3-9/10 seek under decoder read stall

- [1d5de86](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1d5de8604bd8dbab3028920dad64324157829a91): hold the sixteenth sndfile read after playback begins; request backward seek and pause while held, assert no clear or completed seek event, then resume and require sample-exact PCM. Native CI pending.
- [4ca0294](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4ca0294b4a0c1ef3d6127a48e0c1e33eab0f86f9): bound the wait for an outstanding sndfile read before seek to 100 ms using a monotonic deadline. A busy seek returns false, without accessing the in-use handle. Player clears buffered PCM only on a successful decoder seek. Actual sf_seek I/O remains potentially blocking; no auto-retry or new thread.
- [a0066cb](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/a0066cb7a06e999cb641922a07cc3e30ae2e8fdf): fix short soak fixture race with natural EOF; slow explicit-stop cycles, pause before async catalog query, verify paused PCM and require partial playback after stop. CI pending.
- Runs 46383581033, 46383674548, 46383761369 each 15/15. Native job 141728876706 verifies read stall, prefetch open stall and clean shutdown after 4.5-second read hold (4507.4 ms). Soak runs 46383909204 and 46384013336 each 14/15: preceding stall tests pass, then explicit stop after the short fixture already ended. No new production failure established.

### 2026-11-30 — MP3-9/10 cooperative sndfile reader lifetime

- [4639aa3](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4639aa3d0ca73068570e7dba71e882410b928222): eight-cycle native decoder lifecycle exercise, alternating tracks, explicit stop/replay, catalog queries, exact PCM on complete tracks, RSS/thread snapshots and elapsed time. Descriptive short soak only; CI pending. Link the preload test with pthread support explicitly.
- [8a73e00](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8a73e005b14602a296a15ad515dc358bf66b2307): hold real libsndfile read across SIGTERM for 4.5 seconds and require its actual return marker before successful VDR exit. No bounded shutdown claim.
- [4ea3013](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4ea301383c8d157425fe5d2726dea6e0b96861fd): replace sndfile cThread forced cancellation with cooperative stop and join of the existing reader before freeing frame buffer/closing handle. Handle thread-start failure under decoder lock. No additional reader thread or new decoder algorithm. Blocked I/O can still delay shutdown; CI pending.
- [af54351](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/af54351e26638411e97e10da598557ba5566a96c): resolve test interposer symbols through the already loaded libsndfile SONAME rather than relying on RTLD_NEXT visibility for VDR's local plugin dependencies. Runs 46379950526 and 46380126444 failed during initial scan, process exit 85 (symbol lookup), before new stall tests were reached; each 14/15. MB-7 documentation run 46379640198 (a709ed8) verified 15/15.

### 2026-11-30 — MP3-9/10 decoder lifecycle baseline

- [502b23a](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/502b23a2dc6a58def50696968c53d45d467d8eea): extend the existing native job with a test-only libsndfile preload holding one real read or next-track open at the API boundary in a FIFO. Check catalog query, pause/resume during held first read, sample-exact recovery, stop and queue replacement with held speculative open, and VDR shutdown after controlled release. Native CI pending; no production decoder change or new mandatory gate. Release before legacy cancellation deadline; not evidence of permanently blocked I/O safety.

### 2026-11-30 — MB-7 automated acceptance complete

- Verified [73cfd71](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/73cfd712c6d0bd2cfba9cd246dca8a0eec4ecde6) and preceding 3b40c24, 6c6cbec, ccfce0a: 60/60 CI jobs successful, exact native and catalog PASS markers recorded in ROADMAP. Native positive-cache restart, cross-album cancellation, simultaneous scan/playback/refresh and artwork invalidation verified. Public-provider smoke and physical field acceptance remain outstanding. Start existing MP3-9/10 stability/performance follow-up; no release.

### 2026-11-30 — MB-7 remaining native lifecycle and public smoke

- [ccfce0a](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/ccfce0aece9b85cfd9be55b04f242e2568d14f5f): optional public provider smoke using the existing manual baseline workflow input live_online_smoke (default false; continue-on-error; no required CI dependency on provider uptime). Fixed public Radiohead album/release; real search, release lookup/layout and CAA cover transport, no local files or credentials. Not executed; container DNS failure and no workflow dispatch action available in the current connector.
- [6c6cbec](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/6c6cbec85bcb2a76648d83e43434a09260b79b1f): retain the real downloaded-cache fixture entries across process restart, verify opt-out persists, re-enable and deliver the corrected album cover for a track without local artwork; then confirm cache clear through native setup. Native positive cache restart test pending.
- [3b40c24](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/3b40c2426248cf94bb9fdcf9838293460778d280): test-only pacing after the previous provider request, explicit completion handshake for cancelled held TLS handlers, check post-rescan track identity/fingerprints, and report terminal worker status and OSD/provider diagnostics on a missing request. No production changes. Full CI pending.
- Runs 46375071422 (6481d1a) and 46375147410 (6afd71d) each 14/15. Native job 141700806807 passes stale selection and the corrected incremental scan, then times out waiting for the second held provider request at native-gapless.py:846; root cause not yet demonstrated. Cross-album and simultaneous worker tests not verified.

### 2026-11-30 — MB-7 incremental scan fixture correction

- [6481d1a](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/6481d1ad2772ac5827b0120b178d843974c1c1a1): correct the native acceptance test after touching part1 and adding part3. LIBSTATUS counts newly indexed/changed entries, not all catalog rows; expect two indexed, one unchanged, zero incomplete sources, and independently assert three catalog rows. No production behavior changed. CI pending.
- Run 46358047908 (3514796) completed 15/15. Runs 46358199982, 46358374965, 46358505963, 46358742414 and 46358852426 completed 14/15; native test fails at the incremental scan wait. Latest native log 141649170137 confirms NATIVE_ONLINE_STALE_SELECTION=PASS before the failure; catalog job 141649170196 confirms MUSIC_ONLINE_ARTWORK_DISABLE_CONVERSION=PASS. Cross-album and concurrent acceptance not reached.

### 2026-11-30 — MB-7 online artwork delivery invalidation

- [2209e30](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/2209e30b076104f7be7ac0b02a1f3229acff0935): cancel online-origin conversion when its online configuration changes, wake the existing worker condition and revoke an already completed but not yet consumed online image under the same mutex. Preserve completion identity, local conversion and previously displayed images; no new worker or polling. Test-only held ffmpeg wrapper, preseeded CAA cache, local conversion and re-enable recovery; CI pending.
- Verified 9a7b5fc and 335cb41 runs 46357353447 and 46357473628 completed 15/15; native logs include NATIVE_ONLINE_CANCEL_DISABLE, NATIVE_ONLINE_ASSIGNMENT_REMOVE and NATIVE_ONLINE_RESTART_PERSISTENCE PASS. No actual public provider or hardware tests.

### 2026-11-30 — MB-7 transport and native concurrency acceptance

- [1f99dc9](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1f99dc90b77ce0ffb717bee37370f40e5aa536e1): extend restarted native VDR fixture to hold the scanner in a controlled FIFO-backed syscall and a tagged-release refresh at the local TLS peer while PCM advances, check catalog reads, cooperative cancellations and scanner recovery. CI pending, not a real NAS outage.
- [6b7df8e](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/6b7df8e0f2bd52c3bb97fbec945a694101389c2b): native rejection of a candidate after changed source fingerprint, rescan, independent tagged album, close/reopen/album-switch and yellow cancel with held provider response, embedded MBID precedence without HTTP. CI pending.
- [3514796](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/3514796b11877c11a72fa98e78dc08c943eef3c6): actual libcurl HTTPS fixtures for MusicBrainz and CAA (404/429/503, invalid bodies, timeout, cancel, shared cooldown, positive/negative cover cache across processes). Test-only loopback routes and certificate, no external provider. Existing catalog job 141646647210 on run 46358047908 confirms all 16 scenarios, MUSIC_ONLINE_TLS_FAILURES and MUSIC_ONLINE_TLS_CACHE_RESTART PASS; full native matrix pending at observation.
- Verified previous b0b1c07 and 5646c5b runs 46357131987 and 46357242905 completed 15/15; native job 141644095606 confirms NATIVE_ONLINE_ASSIGNMENT_REMOVE=PASS. The later invalidation revision remained 14/15 at observation, native job running.

### 2026-11-30 — MB-6/7 failure and assignment lifecycle

- [9a7b5fc](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/9a7b5fceac7701dd714c47fa10c00680375d6e9f): publish native identification state, result and revision coherently; online opt-out invalidates old candidates, requests cooperative cancellation and retains the worker slot until completion. Native held TLS response test checks disable/re-enable and preservation of the manual choice. CI pending.
- [5646c5b](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5646c5b8f68c16a328c358eea7e682e5e11a0a6e): native online album menu key 1 and confirmation remove only the observed saved assignment on a worker, requiring current local evidence and unchanged observed row. No embedded tag, cover cache, catalog or release metadata deletion. German translations and native decline/confirm fixture after restart. CI pending.
- [b0b1c07](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/b0b1c072deda93ce1b45c20f13feea99bb29e51e): revalidate indexed file evidence after provider I/O before persisting automatic matches or metadata refresh; add standalone stale-response/cancellation, locked/corrupt enrichment DB and missing disc/artist spelling/multiple-disc/deluxe matching tests. No relaxation of automatic matching. CI pending.
- Verified previous acceptance baseline [eefb5ba](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/eefb5ba52151f3a7f417ba5631b7d2c9d4c0f675), run 46355581598, 15/15; preceding runs 46355213069 and 46355479891 also 15/15. Native actual logs confirm manual remote selection, corrected cover, setup, cache clear and process restart persistence; local TLS only, no physical hardware.

### 2026-11-30 — MB-6 native integration acceptance (development)

- [b16c785](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/b16c785b9d0041bf2c0ac686c76a34d1e5524b5c): test-only VDR OSD row/message observer, real confirmation refusal/acceptance, native setup toggle and cache maintenance with remote keys, and real VDR process restart to check saved opt-in and preserved manual assignment. CI pending; no production behavior or dependency change.
- [1400a91](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1400a91f667e9ec5df64ead514c173b3b6607065): prevent stale cached completion from satisfying a new OSD test by starting from the second track; extend existing native fixture with loopback-only TLS MusicBrainz search and release details, actual remote-key review and manual assignment correction, changed cover dimensions and cached manual choice. No external provider traffic, new required check or production transport override. Run 46355213069 observed 14/15 successful, native job still running.
- Verified baseline [664efb1](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/664efb16f4af586e7f7e6d705678046b3422fc3f), [run 46315450744](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46315450744): 15/15 successful; actual catalog and native logs confirm manual/refresh/cache-clear, cached OSD interaction, runtime switch, native SVDRP cache maintenance, local cover precedence, scan stall and 100k OSD regression. Previous d409288 run failed at an OSD cached-status assertion; the same baseline test subsequently passed. New fixture results, actual provider and hardware acceptance remain open.

### 2026-11-29 — Album identity matching (MB)

- [d409288](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d409288fe5b920681953d039ffb27ef28c94ea71): native setup cache status/clear, confirmation, generation-aware online result publication; offline native runtime toggle and cache clearing fixtures, standalone clear safety tests. CI pending.
- [00dcb12](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/00dcb127d803e425e0bb3a47d84a2bafc1937a05): persistent runtime online opt-in control (still requires configured CLI paths), cooperative cancellation, asynchronous cover cache maintenance via SVDRP; CI pending.
- [7750a61](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/7750a610b75cac3e24d4f553307d59206c8447d7): explicit known-release metadata refresh for tagged and assigned albums, blue OSD action and LIBIDENTREFRESH, failure preservation fixtures; no reassignment or file rewrite. CI pending.

- [a959410](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/a959410fd3ca4bc87419816365b70abe058e0572): manual review/selection fixtures, disabled SVDRP command and actual native online album menu via remote keys in preseeded offline test; CI pending.
- [4f40630](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4f40630306c5e6d46b33f0660f56e8a116dbc22d): explicit review preserves existing assignments, user-confirmed manual selection with exact job revision, source and evidence validation, no provider call for selection; native candidate menu and German strings. CI pending.
- [5af46f9](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5af46f9a85cfb39d2274b101bd5bf25e7e6ede20): native track-detail online menu with explicit start/cancel, in-memory completion revision, separate supplemental metadata display and disabled-by-default opt-in; CI pending.

- [11c9022](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/11c9022803be7eff4a9207bb3470745192c03f91): fixtures for release metadata parser, v1-to-v2 assignment DB upgrade/reopen, separate local and online values; run 46314037391 completed 15/15, catalog log 141506691665 contains MUSIC_RELEASE_METADATA=PASS.
- [3858ca5](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/3858ca5d748fb9adb21878a9872c632a7f463f27): retain optional MusicBrainz core release metadata and retrieval timestamp in separate enrichment DB schema v2; no local tag replacement, no implicit refresh; native presentation pending.

- [a6bac91](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/a6bac915aae83c92d5ed3f72a014e8bb58ea5d38): native preseeded untagged cover fixture with HTTP abort shim, cached identification, stale assignment and local artwork precedence; standalone file fingerprint and source identity tests. MUSIC_SAVED_ALBUM_ARTWORK=PASS verified in job 141505749841; native job 141505749574 logged NATIVE_ENRICHED_COVER_CACHE and NATIVE_ENRICHED_LOCAL_PRIORITY PASS; run 46313737541 completed 15/15.
- [534f1f0](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/534f1f008f9eac360886c201d2bb2b0978c13e40): consume confirmed release IDs in existing artwork workers via exact source/path and read-only enrichment lookup; include scan fingerprints in native evidence, reject modified files and old experimental assignments. No implicit provider search. Run 46313610210 completed successfully; untagged native fixture at later revision pending.

- [4f4e272](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4f4e27260b78d865a377f82fb02b5e4860d9115c): optional native identification worker and explicit SVDRP start/status/cancel; local tag precedence, opt-in build and separate database path. Native build and previous baseline CI verified 15/15 at 94f4fe0; no OSD or saved-ID artwork consumption at this revision.
- [c79fb75](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/c79fb7598fa79ffb689ca2b617d1a6b4a4ae3bc6): bounded catalog album adapter and fixtures; CI pending.
- [fbde33c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/fbde33c677b4001e6abc7b176131a2ea48d3cec5): fix C++11 lambda default argument in test after catalog build failure.
- [d532aa6](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d532aa619bd6336eb888089ce772ab261443df72): bounded identification orchestration, opt-in/tag/cache bypass, persisted exact matches, manual stale protection and offline fixtures; original test build failed, fix above.

- [39fff78](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/39fff781e259a942832f8fcec61210dc364cd187): separate versioned SQLite assignment store, manual precedence, stale local evidence detection, explicit correction/removal, reopen and foreign database fixtures; MUSIC_ENRICHMENT=PASS verified in job 141499563014 (run 46311779715, 15/15 jobs successful).
- [2be573a](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/2be573a61efc9baa195fd5e6c43982a3369196ef): fixed-origin MusicBrainz release search and lookup, bounded HTTPS/JSON with shared cover rate slot, cancellation and offline parsing/status fixtures; standalone only, MUSIC_BRAINZ_POLICY=PASS verified in job 141499120211 (run 46311636166, 15/15 jobs successful).

- [733d2fc](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/733d2fcd9e591f9300d3dbc44690f95f08f30590): pure deterministic release matcher, exact/likely/ambiguous/no-match/tagged states, track layout and compilation checks, ASCII and optional Unicode offline fixtures in the existing catalog CI job. At this revision no runtime lookup or enrichment database; both ASCII and Unicode matcher markers subsequently verified in catalog job 141498373992 (run 46311395671).

### 2026-11-29 — Experimental opt-in release covers (MP3-6)

- [25e29d5](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/25e29d5cffcd620e4669607c49501d5cdc2fc5f7): dedicated SQLite CAA front-500 cache, positive and negative TTL, LRU eviction, bounded payload/count, offline tests.
- [60880dd](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/60880ddb0c8e86947ddd6e824398b1c5edeb0a0d): bounded HTTPS transport, fixed provider URL and redirect host validation, cancellation, rate slot, status classification and injectable cache/transport policy; offline tests.
- [70edb74](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/70edb747c49efe504352024e1594eba7ef50e070): separate SQLite application identity, reject foreign nonempty databases.
- [87d9b05](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/87d9b05e66d520f982c5a20a06f945d4c495c66a): opt-in build flag WITH_MUSIC_ONLINE_COVERS and explicit --online-cover-cache path; wire existing native menu, service and replay artwork workers, never OSD/decoder network calls. Native test uses preseeded cache; default package/build unchanged.
- [5da4236](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5da42364835e4a96491940e064f6037ce3eb2685): native fixture aborts before any curl_easy_perform; check local sidecar precedence over cached cover; cooldown on HTTP 429/503; invalid cache never usable. All new CI results pending. Live provider transfer, actual hardware, untagged album matching and setup UI are open.

- Previous HEAD 04ff7ba, run 46256212465: 15/15 jobs; native NATIVE_SCAN_STALL=PASS, scan cancel/status 0.7 ms, service contention and both OSD A/B variants pass; catalog job confirms actual tag round-trips for MP3, FLAC, Vorbis and Opus. No actual NAS hang claimed.

### 2026-11-29 — Online artwork identity foundation (MP3-6)

- [3814c0c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/3814c0cfb00f485f73af25038f045932a2ba68a7): validate exact MusicBrainz release UUID from TagLib MUSICBRAINZ_ALBUMID (reject nil, malformed or ambiguous values; never substitute release group or recording IDs); construct only the fixed Cover Art Archive HTTPS front-500 URL. Test property maps and real MP3/FLAC/Vorbis/Opus tag round-trips. This is a preparatory helper, not wired to runtime or network; CI pending. No schema, runtime configuration or dependency changes.

### 2026-11-29 — Blocked filesystem scan diagnostic (MP3-9/10)

- [b2526a1](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/b2526a1e9b878726b73f0d7c8087732b1c640670): test-only LD_PRELOAD intercepts a scanner fstatat/fstatat64 for the disposable FLAC fixture, blocks in a FIFO read until released; exercise catalog queries, OSD navigation, playback/stop, scan BUSY, cancellation and recovery during/after the stall. Existing native CI job extended, runtime pending. This is controlled interruptible I/O, not a real NAS outage or uninterruptible NFS wait. No production behavior changed.
- Verified previous HEAD 81c0e31, run 46254947539 (15/15), native service contention succeeds both unlocked and locked, exactly one completion per accepted request; both 100k OSD variants passed.

- Verified native OSD A/B test on [4f23005](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4f23005a9251c9d4ad75bade3b883888e0ff8573), run 46253765700 (15/15): first page key-to-Display 1001.589 -> 11.409 ms, dispatcher 999.840 -> 9.748 ms, same 100,002-row fixture. Documentation revision 80db516 also passed 15/15 in run 46253832737. Physical output and latest service contention runtime remain open.

### 2026-11-29 — Native service contention and failure lifecycle (MP3-9/10)

- [60788c6](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/60788c6931b51cbe4226a4dd755e9b94ac302c7d): submit all four service request families and duplicate requests in a single native owner-thread dispatch; assert independent admission, BUSY/zero request ID for duplicates, exactly one completion per accepted request, missing-ID failures and local exclusive-SQLite-lock failures, then verify request slots recover with monotonically increasing IDs. Existing native test job only; CI pending. No provider ABI or production behavior change.

### 2026-11-29 — Native OSD dispatch latency (MP3-10)

- [56a82c4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/56a82c4346417cc2dc0e4df810250da52abd7c45): use VDR's native NeedsFastResponse only for outstanding visible catalog queries; completion/cancellation restores normal input wait. Add opt-in native monotonic tracing of key entry, submission, worker execution, publication, main-thread delivery and menu display. No new polling loop or synthetic remote keys. Runtime verification pending.
- [4f23005](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4f23005a9251c9d4ad75bade3b883888e0ff8573): compare fast and original VDR wait with the same native 100,002-track navigation test in the existing CI job; report per-stage timings without a wall-clock threshold.
- Baseline [b8a1df1](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/b8a1df1efa3ea6b42a4aa975200f54ca245a25aa), run 46250459010: 15/15 green, actual native OSD and unavailable-source regressions passed. Approximately 1004 ms key-to-observed-page latency despite indexed reads below 1 ms. Physical output and real NAS interruption not verified.

### 2026-11-29 — Responsive catalog cancellation and unavailable-source acceptance (MP3-10)

- [d5482c4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d5482c4a71aa518f8f94d71c0f832402b9776d66): native 100,002-entry OSD navigation, page changes, observed remote-key-to-menu latency, process RSS snapshots and recovery from an exclusive database lock. Synthetic entries are never played; no wall-clock performance gate. CI pending.
- [b6b5a91](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/b6b5a9116fbaeaf5ea867b74c0960b433fd3d5c9): correct cancellation test callback signature and require a new playback sequence for missing-file completion. Catalog job 141306675423 passed.
- [065014d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/065014d92e2ebcbd6d590a6be60613d2b54e5835): unavailable-source regressions; preserve catalog IDs, favorites and playlists, restore source and replay without reimport. Standalone scanner regression passed; native acceptance pending.
- [78019dd](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/78019ddccb67edf3ea4b6bf7ceadd21503e4b3c0): cancellable SQLite busy handler for read requests, including schema validation. Superseded searches no longer wait out the full nominal one-second lock retry budget. Writer behavior unchanged. Initial test compilation failed; corrected by b6b5a91.
- ASCII folding optimization 4ea4119 and documentation revision 95185a2 passed all 15 CI jobs in runs 46246522278 and 46246568896. Unicode reference equality and 100k search verified (48974/48951 us).

### 2026-11-29 — Large catalog optimization and service boundary tests (MP3-9/10)

- [4ea4119](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4ea411996e7413dcb7a6b5b72c0df35052a9c565): bypass Unicode normalization allocation for ASCII-only search fields, retain utf8proc for non-ASCII text and existing fallback for malformed input. Exhaustive ASCII-reference comparison added; CI pending.
- Runs 46237676680 and 46237734439 passed 15/15, including invalid ABI payloads, wrong-thread rejection, disabled-library classic playback, exact album and paused queue append, and reentrant event delivery.

- [f306b4e](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/f306b4edc6931aa5348c71478655faa2a8c66987): split service boundary checks into individual SVDRP test commands after the combined command exceeded the test socket timeout in runs 46237293599 and 46237377519. Production service dispatch unchanged; corrected CI pending.
- Full baseline runs 46237121973 (a41eef5) and 46237194966 (cf9d548) passed 15/15, including v6 migration and native controls.

- [a41eef5](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/a41eef5d14be8970db3efcbd6160aaa5936175b5): schema v6 transactional browse, exact album identity and artist/genre indexes, use indexable exact predicates. Preserve read-only v2-v5 and existing IDs, favorites and playlists; explicit v5 migration test.
- [cf9d548](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/cf9d548a590ce9ffb9768ac12c35ac4a9daf7656): deterministic 100k catalog VM-work comparison and elapsed timings, Unicode rare substring and superseded worker request. Catalog job 141265727380 passed.
- [f49dde2](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/f49dde2caa25d2f1a76234d23c7c143b719c938a): native malformed query/edit/play/artwork and ABI/thread contract tests.
- [aaf35ac](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/aaf35ac1824fca779122b160726ce6152f55fffc): sparse favorites driven by membership table, indexable source-group filters. Catalog job 141266292086 passed, sparse favorites VM work reduced from 400000 to 100 approximate instructions.
- [26e2034](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/26e2034ee1bf17eb6dc906d0a358a4a80e35f342): native disabled library/classic fallback, exact album playback and append to paused queue tests. Full native CI pending.
- No physical output acceptance or new release; previously verified packages are from c8faa01 and do not contain the new schema.


### 2026-11-29 — Ubuntu development packaging (MP3-11, brought forward)

- [6f23ca6](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/6f23ca6f793e314da122c33ada58fb40bc49ee49): installed VDR header directory support and Debian compiler/linker flags; adapted package build rules.
- [89862f4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/89862f4a07d93806e67852cc6fe97441571125d4): reproducible snapshot source staging from the original checksum-pinned yaVDR 0.10.5-0yavdr0~focal Debian archive. Preserve original helpers, conffiles, attribution and split MP3/MPlayer packages; enable optional catalog build, retain runtime opt-in. Add state directory ownership, no database deletion, package service header and reference skin XML.
- [f5ce7e7](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/f5ce7e79a6eedcb03569e7312b6a8b30457b39e4): Noble/Resolute source package and binary build workflow, package contents and ELF dependencies checked. Run 46236275108 passed both distribution builds (amd64). Stock VDR ABI, not the target yaVDR 2.8.4 PPA.
- [c8faa01](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/c8faa0117a080ff03e56fa987b5bfcf4aa9b5c34): separate target PPA profile requiring actual 2.8.4 vdr-dev, isolated install/upgrade and configuration/state preservation tests; include source buildinfo in artifacts. Run 46236613613 passed all four stock/Seahawk builds, old package upgrades and package load tests. Both target builds resolved 2.8.4-0yavdr1 and vdr-abi-2.8.4-0yavdr; no production installation.
- Native service control test correction 0eb176b verified 15/15 in run 46235603093; actual event delivery and reentrant state passed. No production installation or Launchpad publication.


### 2026-11-29 — Native service API groundwork (MP3-9)

- [0eb176b](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/0eb176bf6721d7f58d1c620179653e836d4762f7): match exact event kind and mode in native seek/stop assertions. The previous wait [c5ce3fe](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/c5ce3fe4374f9d437915b27c744cba11f3c16355) could match unrelated numeric fields. Full CI verification pending.
- Run 46232279728 (c5ce3fe): 14/15 jobs; native catalog services, exact FLAC and MP3 sample counts, mixed-rate transition, gain peak and cache replay passed. Final stop-event assertion failed; no complete green claim.

- [8849f68](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8849f6876069ecf60721b647d5c0231e2e0db996): zero SF_INFO on every sndfile open, including after validation; add debug error details. Intermittent WAV/Opus startup failure root cause still to be confirmed.
- [762dfcd](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/762dfcd67616f9fa3c486f1446a34139af474f7a): dispatch SVDRP test-consumer calls on the VDR main thread; synchronize test result capture; add scan and local PNG artwork service coverage.
- [d390bd4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d390bd4cdf4aa71d5cea6881700e2c62edff5c37): asynchronous artwork by catalog ID and scan control, separate bounded query/conversion worker.
- [0bb21be](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/0bb21beed5f78e29415ebe6b446c7f2dae600d88): native service consumer test for catalog paging, favorites, playlist edits and identity playback without OSD; separate control test after dedicated libmad.
- [22501f9](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/22501f9edca06aa13a2f0869c91cd4cae2c214be): async track/album/playlist playback, explicit append/replace and bounded shared catalog edits.
- [3a9afda](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/3a9afda9d312de5f45e59198c482e5646fcb4287): separate catalog query worker and bounded page completion broadcast.
- [196d2e6](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/196d2e6c6c04f203c5e64a04291f0c53fa191885): native consumer and standalone event queue tests, explicit loop/shuffle controls, observe actual title start instead of selected queue row.
- [5e0d524](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5e0d5245224d4e0e976f8e9d351064d5e659c310): versioned playback snapshot/control and main-thread event broadcast independent of OSD visibility; catalog identity, queue, seek, scan and write notifications.
- CI compile matrix/catalog tests passed on intermediate revisions; native control test failed and service test confirmed WRONG_THREAD from SVDRP. Main-thread consumer dispatch added, full acceptance pending. Mixed-rate and peak protection tests independently passed.

### 2026-11-29 — Audio transition and loudness regression work (MP3-8)

- [6cb0696](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/6cb06966caba24d1d0092ac1040526771a05d567): native control regression for seek, next/previous, repeat, shuffle and stop, plus test-start observation fix.
- [e37fb73](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/e37fb733324bedf2080db0dafaa22e640a00c0b9): native mixed-rate PCM counts, peak-limited gain, and dedicated libmad split-MP3 regression; standalone Xing/LAME metadata fixture.
- [59eb897](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/59eb8972bd354cabf8167e2004acd1f0612888fe): trim validated local Xing/Info/LAME encoder delay and padding and preserve final libmad bytes with a bounded EOF guard.
- [ab39bca](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/ab39bca0557b635afe90f03a5c265a7ae1804fb5): stateful rational-phase linear resampling and EOF tail; exact block-invariance/count tests, CI 15/15.
- [8431af6](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8431af6d1e77e45fbe7a6cc0aaf3a60d6ff27cc8): avoid redundant sndfile startup seek, close validation handle, improve failure logging and repeat cached native playback. CI 15/15. Earlier Opus start failure not conclusively reproduced.
- [19b299c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/19b299cb39f403f699ff8af7c609788dbdd88ce1): validate Opus R128 tags (RFC 7845), retain -23 LUFS reference, do not duplicate header gain, bump metadata probe revision. Real MP3/FLAC/Vorbis/Opus tag fixtures passed, CI 15/15.
- bbb3f8a native log: ReplayGain track/album energy ratios 0.250000/0.062497 and split-FLAC sample hash/count 768692 bytes, boundary packet interval 15276 us, next decoder prefetch confirmed. 15/15 jobs.
- New dedicated transition/control CI and physical output acceptance remain pending.

### 2026-11-28 — ReplayGain and next-track preparation (MP3-8)

- [881736d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/881736debe9f1eaf2dabbe5668cb187f94044b4a): native split-FLAC transition test compares complete sample bytes via hash and observes packet interval; CI pending, physical gaplessness not established.
- [ae7b46d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/ae7b46dada6ec41fa7644e1272a12c7de06ea8e1): prepare the next known local catalog decoder on a separate worker; nonblocking conditional transfer, original start path as fallback.
- [3df8282](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/3df8282726a4efc0892a37e7ad4e1b2381d2f): bounded prefetch worker and ownership/cancellation regression.
- [9be3c13](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/9be3c132f71ec1ffd7a175fd2117ac69c10e572b): real MP3/FLAC/Vorbis tag fixtures, v4-to-v5 migration regression and native track/album PCM amplitude assertions.
- [89f605a](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/89f605a17d63af684ec16a2f69b945fe3739a5be): exclusive catalog ReplayGain track/album/off modes; preserve classic normalization, pass metadata in immutable queue clones. CI 15/15.
- [036ef8e](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/036ef8e33ad3eaca8a47a00df261b567f33d25d0): schema v5 migration, nullable validated gain/peak metadata, locale-independent parsing and peak-limited multiplier. CI 15/15.
- Previous Skin Designer batch f2a06f0: all 15 jobs passed; actual optional API link and standalone private preview file lifecycle verified. Physical rendering open.

### 2026-11-28 — Optional native Skin Designer previews (MP3-6)

- [c810982](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/c81098275f17d905780dfbd4cc192da4c804b819): diagnostic optional API build against SHA-256-pinned Skin Designer 1.3.1 source and VDR 2.8.4, no required gate.
- [1040482](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1040482453ad34c4057461c4cbccb11d2fbd44a1): reference album/detail XML templates and selectable detail title row.
- [8bfdd63](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8bfdd635ed37a3b989d1efade2460f260d00aba9): optional native skin token adapter, focused album/detail requests, completion dispatch and native text fallback.
- [969745e](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/969745e15504a465cafd720ce84688ef299729f7): private temporary preview files written on worker, unique paths, two-file retention, regression and shutdown cleanup.
- Actual CI on e5a485b, 14/14: native playback without ffmpeg, embedded/local Full HD still and corrupt/missing fallback, independent PNG preview/cache and corrected catalog tests passed. New adapter/physical output still unverified.

### 2026-11-28 — Native artwork fallback acceptance (MP3-6)

- Add native converter-absent playback regression with a distinct valid cover to force a cache miss and a private test-only PATH ([5f44921](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5f44921f950c64530e997193be0656d323dc042a)); CI pending.
- Verified a2de627, 14/14 CI jobs; standalone missing/corrupt/default/stale regression and native missing/corrupt fallback with complete PCM passed. No physical WARPy test.

### 2026-11-28 — Library artwork groundwork (MP3-6)

- Add asynchronous bounded PNG preview rendering, independent worker instances, cache and regression tests ([5edebe7](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5edebe7bae1c9c0b4c5ea46db1673e94d2d79b63)); not yet wired to OSD; CI pending.
- Expose deterministic relative album artwork candidates without schema change ([978838e](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/978838ec2423d8937579c9dd7f99707d5d7106e9), [427349f](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/427349fe22505e6327d4da2d75e0b00698f4823c)); tests added, CI pending.

### 2026-11-28 — Modern HD replay covers (MP3-6)

- Retry the configured default image when a signature-valid cover fails conversion; add missing/corrupt cover, stale completion and native fallback/full PCM regression ([a2de627](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/a2de627c4eeee095cec3a7e83e291b9aaa956a60)); CI pending.
- Verified [3b7ff4e](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/3b7ff4e14dec6d48b0f905819b9d1a6afa336eeb): all 14 CI jobs passed; actual native logs confirm decoded 1920x1080 layout, embedded/local Full HD still pictures and complete PCM; standalone logs confirm all resolutions, cache, cancellation, SD retry and missing ffmpeg. Physical WARPy remains unverified.

- Add regression for forced HD converter failure (SD retry) and unavailable optional ffmpeg ([9f9fdeb](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/9f9fdeb61e771633cd741785adc64b22894141a5)); CI pending. Correct native probe to parse structured ffprobe JSON dimensions rather than assuming CSV contains no side-data columns.

- Reuse one converted cover by exact source bytes and mode; test cache reuse and independently decoded HD foreground/background layout ([df8e02f](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/df8e02f0c7da48be90299364d859c31ee548381a)); CI pending.
- Add native Full HD still-picture dimension/hash assertion and standalone SD/HD/Full HD resolution regression ([60dc50b](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/60dc50b890af6454ce32a614f21b0edd33f59d45)); standalone catalog job passed, native pending.
- Add persistent Catalog cover resolution (SD/HD/Full HD, Full HD default for catalog), sharp uncropped foreground with blurred dimmed background and OSD clearance, SD retry on conversion failure, German setup label ([5811224](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5811224f1800aa38736e198189a3d0003543aba0)); native CI pending. No automatic device capability negotiation.
- Verified previous asynchronous native SD replay artwork on 48949c3: 14/14, actual embedded and local cover still-picture hashes and complete audio playback passed.


### 2026-11-28 — Asynchronous native catalog replay artwork (MP3-6)

- Clear stale cover on track transition, test worker cancellation and real MPEG conversion ([9abb455](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/9abb4556869e925362cb2d359599459c630cd99d)); CI pending.
- Keep pending cover through audio-buffer drain, restrict converter demuxer/pixel count, add native device hash and full PCM checks for embedded and local covers ([427fcad](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/427fcadf6cf74b71f7f6f5ad6882464c51868c7f)); CI pending.
- Connect optional catalog replay artwork to existing Images mode via a plugin-owned cancellable worker, optional ffmpeg executable, private temporary files and VDR StillPicture API; preserve classic image path ([018a822](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/018a822bc6aec69b8451bf066ddd965291add2d9)); CI pending. Physical output not verified.
- Verified prior artwork extraction and native two-track reorder/persistence on 2bf9c34, CI 14/14, actual native and catalog logs checked.


### 2026-11-28 — Artwork extraction groundwork (MP3-6)

- Real generated PNG roundtrip fixture for embedded covers in audio files; require absolute source path ([fca5645](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/fca5645cca249fbe1118a78ed275b447033b06ed)); CI pending.
- Standalone worker-oriented local/embedded cover extraction, bounded returned data, path/symlink/nonregular checks and optional TagLib support for MP3/FLAC/Vorbis/Opus ([adb21a4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/adb21a4b76e96469c43a28f980c19fe89e07fc89)); tests added, CI pending. Not yet wired to native OSD or replay.
- Verified single-track native playlist creation, playback, restart persistence and removal on fa75cbb, 14/14 jobs; Unicode-enabled build and standalone case-folding tests on d377ffd, 14/14 jobs.


### 2026-11-28 — Named music playlists and Unicode search (MP3-7)

- Extend native tests to two-track playlist creation, reorder via remote keys, exact PCM total, restart order and removal ([ac025b1](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/ac025b108f6f8a3858b9d94f9e989716705d11d9)); CI pending.
- Query playlists via their ordered membership index, retain selected track during reorder ([3221c8f](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/3221c8f91c6aa5d9310c5f0eb81bdb30dd08f263)); CI pending.
- Optional utf8proc Unicode normalization and case folding for literal search; ASCII fallback remains, no new mandatory dependency ([d377ffd](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d377ffda13f5ede8517ac679756c4d11c25e9f4f)); standalone ASCII/Unicode catalog CI passed, native build verification pending.
- Native playlist creation, playback, restart and removal test plus ordered query tests ([fa75cbb](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/fa75cbb65236882493eb095d3ad9c684de6465e7)); standalone tests passed, native pending.
- Native named playlist menu, asynchronous create/append/remove/rename/delete/move edits via shared write worker, complete-list playback, German translations ([1409c30](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1409c30264d7138299c3d172b7442a347cf30ee7)); CI 14/14 passed, targeted playlist test added separately.
- Schema v4 migration for global named playlists and stable ordered unique track membership; v2/v3 read compatibility; transaction/rollback/reorder/rename/delete tests ([345060b](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/345060b306ddbe3e3d8da65e3f3aca53bf60fe4c)); CI 14/14 passed.
- Verified previous favorites commits on 53040a1: 14/14 jobs, actual native favorites storage/playback/restart/removal across decoder variants.


### 2026-11-28 — Native search, favorites and playback control (MP3-7/10)

- Add native favorites creation, result playback, restart persistence and removal test, preserve favorites across metadata upserts, and refresh stale query snapshots on edit ([5ff42b5](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5ff42b53dec84811146d78c8dcaeea6e04d20cef)); CI pending at documentation time.
- Add Favorites home entry, green add/remove action in track details and separate acknowledged asynchronous write worker; accepted edits are drained on shutdown, not replaced by read queries ([6284d8d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/6284d8d2eea756703c5475e1ff5ba7f61e1d7939)); CI pending at documentation time.
- Add schema v3 with favorites keyed by stable track ID, transactional explicit scan migration, v2 read compatibility and no implicit edit migration. Standalone catalog/query tests pass ([d065d02](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d065d027a70f20a6ea1f35ae2b716dc8c5a12b35)).
- Translate the new library menus and search into German; normalize German PO header/content to UTF-8 ([09a4f68](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/09a4f6811ef2a9a2a13534ffe9b3250a020ea384)); CI 14/14 passed.
- Respect pause and queue changes before sending PCM; clear stale decoder state after successful seek; assert pause sends no PCM and replacement plays only the new track ([88b24c0](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/88b24c04432be7a3fee52054ff601d2e396923ee)); 14/14 jobs passed, native logs checked.
- Interrupt superseded SQLite VM queries through a progress callback and test search via actual native OSD remote keys ([4fce11c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4fce11c7f09f7355dc5de02aa08698b1fa9f3fb3)); CI 14/14 passed.
- Add asynchronous native search across title, artist, album, album artist and genre, with playable results ([7d34c6b](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/7d34c6bbac92506d7cd5959a05d50cbdaa9265fc)); 14/14 jobs passed. Full Unicode case folding remains open.
- Restore persisted EnqueueSongs parsing, replace a queue atomically under manager lock ([597b9b0](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/597b9b00fb8036aa9ba101dda930a196b7402df5)); 14/14 jobs passed, native pause/resume/paused replacement with background scan enabled verified.


### 2026-11-28 — Native runtime, queue ownership and library playback (MP3-1/5/10)

- Extend native regression with pause/resume, replacement of a paused queue and enabled background scanner ([bf93ae0](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/bf93ae00e50ab1d4088d76c3722e1a3fb6b88ab5)); CI pending.
- Add native cache restart and standalone libmad/Vorbis playback without sndfile ([cbcdf1c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/cbcdf1cf9784981f0f5f0a0b7c652030496262ea)); CI pending.
- Preserve normalization only for same-decoder cache updates; serialize a consistent cache snapshot and write outside shared lock; fix MP3/sndfile debug formats ([74da187](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/74da187d197114d2172520da566ac435ad5d4922)); 14/14 jobs passed, native PCM and OSD results verified.
- Fix CURR reporting after album ends while library menu stays open; compare whole-album PCM count to individually played tracks ([78354e3](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/78354e3476a98fbfd3ce3357a525b9333ddfa25d)); 14/14 passed, actual native OSD track and album test verified (2112000 PCM bytes).

- Exercise native library menus, track details and complete album playback through VDR remote keys and a test-only status observer ([298d7d5](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/298d7d538a4c9065ed498068f70091118af92511)); first run passed OSD track playback and decoded the album, but failed the end-status assertion with the menu still open. Corrected in 78354e3.
- Add native catalog track and whole-album playback, exact source/relative path validation, local-only decoder selection and bounded album query. Fix atomic debug argument compilation regression ([504b764](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/504b764b6d53bd471c0884dc3d9c19dd8aa19b25)); 14/14 jobs passed, real classic playback and standalone path/album query logs checked.
- Dispatch play/pause/restart/seek to decoder owner thread; asynchronous startup, join instead of unsafe forced cancellation, bounded/coalesced command queue ([8b9f1c7](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8b9f1c7d40f92f9f8927b661aa4577cc81fe0667)). Initial CI failed on legacy printf calls with atomic arguments; corrected in 504b764.
- Separate playback/background scan decoder ownership from the queue; remove synchronous manager release waits; join scanner before cache shutdown; atomic source references ([5dcf817](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5dcf8170c829a0d0c1946fd11c9bd0f692140e64)). 14/14 jobs passed, real native classic playback logs checked.
- Start a complete VDR 2.8.4 process in isolated CI directories with a test-only PCM sink, actual generated MP3/FLAC/Vorbis/Opus/WAV, scan and incremental rescan, native playback and shutdown ([f24cd89](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/f24cd8929ca861c90c9771d3617864b7b0e237f1)). 14/14 jobs passed, native runtime output checked.
- Read replay metadata snapshots instead of calling decoders from the OSD; retain stream metadata refresh and avoid decoder probes for filename-only playlist display ([d95e50e](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d95e50ee9388dbe9ae4a3827c6e86ec9957ac7c2)). 14/14 jobs passed.

The native sink verifies nonzero PCM delivery through VDR, not physical sound or WARPy. A blocked decoder can still delay detach/shutdown; physical output and unavailable NAS tests are open.

### 2026-11-28 — Cache concurrency hardening (MP3-1/2/10)

- Copy converted tag text while holding the charset converter lock; correct unsigned cache size formatting/parsing and filesystem ID format arguments ([3b357fd](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/3b357fdd78f7d880a9d2cdc0bb7f611eb0c16fc8)).
- Move legacy cache purge filesystem checks outside the shared lock; reject stale snapshots by entry revision, retain entries on transient I/O/access errors and destroy entries with their mutex unlocked ([300facd](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/300facd74ea8561b2cc7c7e0c8c1ca8cd9fbc0a2)). Blocked NAS calls and native playback transition/shutdown tests remain open. CI results for these changes are not yet verified at documentation time.

### 2026-11-28 — Native OSD preview and VDR load validation (MP3-1/5)

- Build complete VDR 2.8.4 and load both plugins with --version; inspect direct dependencies ([1b78c05](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1b78c05bb3abb99bc25f94c87ebc2223215f631d)). All 14 CI jobs passed; load log verified.
- Native opt-in music library OSD with asynchronous group/track navigation, detail views, pagination, scan controls and classic menu access ([fcb788b](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/fcb788bac0548859e1db8ec49892066d944233da)). All 13 CI jobs passed; OSD runtime acceptance and library playback remain open.
- Add event-driven query worker and regression test ([459a617](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/459a617877a0d0a0e48ba5bdb6496d90473cff70)); 13/13 jobs passed, test output verified.
- Add strict read-only catalog opening and rejection tests ([cd8af34](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/cd8af34227fb8f94725a3e61ca3ef1ad48cddb7f)); CI succeeded.
- Fix legacy debug macro collision with TagLib headers ([f47b15f](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/f47b15f8e2778d88cc51b1e43954d3a7e3531b39)); all 13 CI jobs passed, including four real audio tag fixtures.

### 2026-11-28 — VDR 2.8.4 and embedded metadata (MP3-1/2/4)

- MP3-4: optional TagLib catalog metadata extraction, explicit compilation handling, track/disc/year parsing, UTF-8 tag fixtures and SQLite-only build coverage ([5685e20](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5685e205e7d053f7dbbecd8878c46fbd7402030f)). Initial CI had two TagLib-enabled build failures; standalone metadata tests passed. Build conflict fixed in f47b15f.
- Refresh pre-v10 local Vorbis metadata; advance native catalog probe revision ([881ff05](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/881ff0502ba6aa6d494d3cbaff3fdb3e5528d027)).
- Reject mismatched decoder cache metadata, fix Vorbis tag matching and DATE handling ([621874f](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/621874f239d59059657a7c642aa3162ca506164a)).
- Add pinned VDR 2.8.4/API 14 build matrix alongside Noble VDR 2.6.0 ([98c093c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/98c093c598e5b40001f3cfeb7c0d3f439e6dcd4c)). All 11 CI jobs passed; five target-version logs checked.

Validation: original incremental C++ regression tests verified in CI on d2bde9f; VDR 2.8.4 plugin compilation verified on 98c093c. TagLib checks subsequently passed at f47b15f. Native runtime acceptance remains open. See ROADMAP.md for exact run IDs.

### 2026-11-28 — Incremental catalog scans (MP3-4)

- 14:21:51 — docs: record incremental scanner changes and SQL-only verification ([dc65955](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/dc659557a7fba19f283e0cc4155f9abb070801f5))
- 14:21:39 — docs: describe incremental catalog scans and schema migration ([1151f5d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1151f5d5f5872fd06166e6d3594ae89d23a9b8c0))
- 14:21:20 — MP3-4: add v1 to v2 migration and stable identity regression tests ([3b6fae5](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/3b6fae5a10ba3178b4c19ad3949cbbd2edd47e51))
- 14:21:12 — MP3-4: cover incremental scan, forced refresh and file changes ([9ef3794](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/9ef379482442480836e4647425108800060a7d9f))
- 14:21:00 — MP3-4: use incremental native scans and expose LIBSCAN FULL ([b4a82a1](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/b4a82a11f1cf14125cdaaa64a68eea54c19f9605))
- 14:20:51 — MP3-4: allow explicit full scans without invalidating fingerprints ([9633185](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/9633185225640972f6aab21ecc31485dee358a0a))
- 14:20:32 — MP3-4: skip unchanged tracks with versioned filesystem fingerprints ([8b7bf1f](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8b7bf1f288f97aa38da17ea0795dd91215a005cb))
- 14:20:24 — MP3-4: migrate catalog to v2 and persist scan fingerprints ([299fe6d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/299fe6d3923ea1c860d3b64c07951a48e5b128a0))

Validation: SQL-only migration, upsert and fingerprint check passed locally (SQLite 3.46.1). At that point new C++ regression tests and native VDR build were unverified; subsequently passed (see sections above). Existing track IDs are preserved; no destructive reconciliation or automatic deletion.

### 2026-11-28 — Documentation

- Maintain this changelog, the README and the roadmap alongside development. The original upstream HISTORY remains intact.
- Establish the changelog from all 37 development commits ([8657282](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/86572822d32824522036cde38498697398cb4091)).
- Require ongoing documentation maintenance in AGENTS.md ([ab3fa8d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/ab3fa8d370ef7ba0cea4e0a220ec6113bd588a62)).
- Clarify the current experimental status and documentation links in README ([321df2b](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/321df2bb1c7f7597dcb1c6a4614c5beff71b029e)).

### 2026-11-28 — Native catalog integration and scan controls (MP3-4)

- 14:05:24 — MP3-4: record native integration and exact worker validation evidence ([2b5c3d3](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/2b5c3d3c338be05321ec6887726c15b9626f065d))
- 14:05:09 — MP3-4: document experimental native library activation and scan controls ([1a9ff29](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1a9ff2907e2ad253862410ab21aba4cd02d13be6))
- 14:04:57 — MP3-4: test opt-in library build and standalone worker in CI ([b8c83a8](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/b8c83a81e3a4b1fd3506be025976032265c84c76))
- 14:04:43 — MP3-4: opt-in SQLite linkage without changing default or MPlayer dependencies ([714b3e0](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/714b3e03becfe23f0366470b4e75f6dbe8040528))
- 14:04:33 — MP3-4: integrate opt-in native catalog worker and SVDRP scan commands ([f9ad70f](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/f9ad70fc0740b04df1508a2a186c3f4eae49a8d8))
- 14:04:01 — MP3-4: prevent stream decoder selection in library scans ([5846ed4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5846ed441427e81441fde7f90a4d339301d1fd4d))
- 14:03:58 — MP3-4: declare local-only decoder selection for catalog scans ([6a165f6](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/6a165f6b6b9a23593e3ae134f28bde840d120b2e))
- 14:03:40 — MP3-4: test worker cancellation restart and failure handling ([c5fefeb](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/c5fefeb180fafc24971f421044003fda03fafecd))
- 14:03:24 — MP3-4: add single-job cancellable worker lifecycle ([a6e721b](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/a6e721b2481d9a23824220bac8a199706301e386))

### 2026-11-28 — Catalog navigation and source traversal (MP3-3/4)

- 13:59:18 — MP3-3/4: record verified navigation and traversal tests, integration limitations ([6ea5757](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/6ea57575453c8c9e3c3d3c6aa4473fa5fd34f900))
- 13:59:02 — MP3-4: add scanner smoke test to standalone CI job ([cd8eea5](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/cd8eea559125121e072b882912240f9a610dd08c))
- 13:58:39 — MP3-4: test source traversal cancellation and unavailable source retention ([2a566f4](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/2a566f45e8b7ee22da1623df270b87d201e7bc11))
- 13:58:29 — MP3-4: add cancellable non-destructive local source traversal ([14c4de3](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/14c4de36f7498d877448f9dc54da1dc2f4d94da9))
- 13:57:55 — MP3-3: test grouped navigation and exact compilation album drilldown ([9529176](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/9529176d01fc4deb201bceb3ded1f4eaa7b72300))
- 13:57:48 — MP3-3: disambiguate exact album artist filters including untagged artists ([c46749c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/c46749c409e7802a73c392b8b03a85ecaafb441f))
- 13:57:40 — MP3-3: add grouped artist album and genre navigation ([1a486a3](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1a486a3994d104696b97cfaef2eca7acb946270b))
- 13:57:05 — MP3-3: cover pagination, literal search, rollback and offline source preservation ([8e8eb92](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8e8eb921bd8561acfbfff80e199c445d33f48f3e))
- 13:56:56 — MP3-3: add bounded catalog queries and atomic non-destructive scan batches ([942ee58](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/942ee58d39556f553091117f4ae7e90fc6e07845))

### 2026-11-28 — Seek synchronization and SQLite core (MP3-1/3)

- 13:54:32 — MP3-3: document verified catalog tests and remaining integration work ([37694d3](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/37694d352ae1c87af01d9df12b05c00880e7e296))
- 13:54:19 — MP3-3: run independent catalog smoke test in CI ([9b94be0](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/9b94be057e00c85e68158cef8fcf59e5e00035b2))
- 13:54:13 — MP3-3: verify Unicode roundtrip and reject unrelated databases ([39e5f70](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/39e5f7081d775eb54930784c00a268ae904d3e88))
- 13:53:40 — MP3-3: add standalone catalog smoke test ([9ec3d9d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/9ec3d9d01b7b4051c5ed088acdd6a94bd134d764))
- 13:53:33 — MP3-3: add independent SQLite catalog core with schema identity and upsert ([f1c671d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/f1c671de374fb5e977c4c272686f8e96ad308457))
- 13:52:44 — MP3-1: serialize sndfile seek with outstanding background read ([ed0ea10](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/ed0ea102a81becdf3f7c1761b158a2d547eb55db))
- 13:52:34 — MP3-1: track in-flight sndfile reads ([c5ec2e9](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/c5ec2e9151162ceb7db022ec2a7b5176fa31d8cb))

### 2026-11-28 — Audio metadata and decoder fixes (MP3-0/1/2)

- 13:47:13 — MP3-0: record decoder changes, actual library probe and outstanding validation ([d71177d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d71177d97dc64c12981f157455f26b38037f9eee))
- 13:47:01 — MP3-1: compute sndfile duration from full-width frame count ([a476052](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/a476052ff73b54e1543afe7be4bd0329a3e1d56f))
- 13:46:37 — MP3-2: activate selective upgrade to metadata cache version 9 ([633063a](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/633063a03e898afb680fcc15b7324d52036e91a2))
- 13:46:34 — MP3-2: bound date parsing to the actual string length ([2e325af](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/2e325af98ecb029399f79472407a489857751c8d))
- 13:46:28 — MP3-2: prepare selective metadata cache refresh and preserve equals signs ([169065c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/169065cf3efc71c9b1c75d0dec658de98f49848d))
- 13:46:06 — MP3-2: read embedded sndfile title artist album and year tags ([9b472a8](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/9b472a87829e540ecb7163e41d5a907c2eeccb60))
- 13:45:56 — MP3-2: expose existing sndfile tag reader to metadata scanner ([6cdd609](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/6cdd60989b962fe234ad442153efd8223aa2d787))
- 13:45:29 — MP3-1: preserve 64-bit sndfile seek offsets and guard invalid audio parameters ([1b94e8e](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1b94e8e1e83c184adc3bbbc00923a834ab13d7b6))

### 2026-11-28 — Project foundation (MP3-0/1)

- 13:39:15 — MP3-0: add non-blocking standalone build matrix ([7e3df4a](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/7e3df4ae2e019f5712f14b98a89ac95ac81eb8a1))
- 13:38:54 — MP3-1: use the declared MP3 service payload type ([b67e528](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/b67e5289180bd241573f6830e9d173583e21b73d))
- 13:38:47 — MP3-0: document baseline findings and incremental roadmap ([8cf075b](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8cf075b0aaa45a1d11c07898a1049eab6fde057d))
- 13:38:34 — MP3-0: establish standalone plugin development rules ([bdc21c6](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/bdc21c685db7450f2d9f6bdd8ec867fe6a3210c9))

### Validation and limitations

- The catalog, scanner and worker have standalone smoke-test evidence recorded in ROADMAP.md. The libsndfile format probe is a library-level test, not a VDR playback test.
- Plugin compilation and CI job logs verified for VDR 2.6.0 and 2.8.4 at the revisions listed in ROADMAP.md; incremental skipping has C++ test evidence. Native catalog integration remains experimental and opt-in. Native OSD library navigation is implemented and compile-tested; native OSD/scan/playback acceptance, additional metadata edge cases and hardware playback checks are pending.
- No release version bump has been made by the fork.

## Upstream baseline

- 2025-01-03 — Version 0.10.5 ([e48c800](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/e48c8008e63bc8c5cb8d1edef78fdc5b11442eac)). Earlier upstream versions and attribution remain in [HISTORY](HISTORY).

Exact-track results may carry a configured local source root and complete relative path; this is provider evidence only, not a file-access grant. Native VDR service regression covers both fixture tracks and a missing ID.

- Native package regression: derive the exact VDR Setup OSD title from the executable under test, including yaVDR VDR 2.8.3, instead of assuming VDR 2.8.4.
