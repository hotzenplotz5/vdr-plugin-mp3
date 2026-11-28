# Development instructions

## Project scope
Modernize the existing VDR MP3 plugin and bring Muggle-inspired library features to native VDR. VDR-Suite is an optional consumer, never a dependency.

- Preserve native VDR operation, source configuration, directory browsing, playlists, remote control, SVDRP and existing service contracts. Preserve the sibling MPlayer plugin and shared code/build behavior.
- Keep the music library optional. Use local SQLite without an external database server; retain classic browsing when disabled or unavailable. The plugin owns its library; consumers use generic versioned interfaces, never the database file directly.
- Keep scanning, network lookups and expensive metadata processing out of the OSD and playback hot paths. Bound background work, handle cancellation and shutdown, and avoid holding locks across external callbacks. No periodic client polling for playback state; provide change events independent of OSD visibility.
- Preserve existing decoder paths until replacements have been verified. Test native VDR without Suite, then optional integration. Target VDR 2.8.4 and common output plugins including WARPy; do not claim compatibility without evidence.
- Preserve GPL licensing, attribution and upstream-friendly incremental changes. Do not silently import Muggle code; assess licensing and compatibility before reuse.
- Keep changes on master unless the maintainer explicitly requests otherwise. Do not add mandatory CI gates or install on production systems.
- Read relevant existing code and nested instructions before editing. Do not invent test results; record commands, exact revisions, actual results and remaining limitations. Keep ROADMAP.md current. Separate documentation, build changes and behavior changes into reviewable commits.
- New features must degrade gracefully when optional dependencies are absent. No mandatory VDR-Suite packages or additional daemons.

## Required documentation maintenance

- Update CHANGELOG.md for every meaningful development change in the same development batch, under Unreleased until a release is explicitly made. Keep entries chronological (newest first), dated, and linked to implementation commit SHAs when available. Record features, fixes, compatibility changes, migrations, build/packaging changes and validation status. Do not invent release dates or successful tests.
- Maintain README as the current user-facing guide: supported modes, requirements, build/install instructions, configuration, native usage, optional integrations, limitations and upgrade instructions. Update it whenever user-visible behavior or requirements change. Distinguish implemented, experimental and planned features.
- Maintain ROADMAP.md for architecture, development phases, exact test evidence and remaining tasks. Do not use it as a substitute for the changelog or user documentation.
- Preserve upstream HISTORY and attribution. Do not bump the release version merely because a development change was committed.
- Before reporting a development batch finished, check that these documents agree with the actual code and verification status.
