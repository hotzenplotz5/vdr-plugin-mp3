/*
 * MP3/MPlayer plugin to VDR (C++)
 *
 * (C) 2001-2006 Stefan Huelswitt <s.huelswitt@gmx.de>
 *
 * This code is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This code is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 * Or, point your browser to http://www.gnu.org/copyleft/gpl.html
 */

#ifndef ___SERVICE_H
#define ___SERVICE_H

#include <stdint.h>

struct MP3ServiceData {
  int result;
  union {
    const char *filename;
    } data;
  };

struct MPlayerServiceData {
  int result;
  union {
    const char *filename;
    } data;
  };

// Generic native VDR service ABI. No SQLite, TagLib or Suite types.
// Initialize size to sizeof(struct). A null Data pointer is a feature probe.
enum MP3CapabilityV1 {
  MP3_CAP_PLAYBACK_STATE=1, MP3_CAP_PLAYBACK_CONTROL=2,
  MP3_CAP_EVENTS=4, MP3_CAP_LIBRARY_ENABLED=8, MP3_CAP_CATALOG_QUERY=16, MP3_CAP_CATALOG_PLAY=32,
  MP3_CAP_CATALOG_EDIT=64, MP3_CAP_ARTWORK=128, MP3_CAP_SCAN_CONTROL=256,
  MP3_CAP_FILTERED_ALBUMS=512, MP3_CAP_ALBUM_ARTWORK_ID=1024, MP3_CAP_ALBUM_SOURCE_ALIAS=2048,
  MP3_CAP_ALBUM_ALIAS_PLAY=4096, MP3_CAP_QUEUE_PAGE=8192, MP3_CAP_LYRICS_PAGE=16384, MP3_CAP_EXACT_TRACK_QUERY=32768, MP3_CAP_TRACK_AUDIO_QUERY=65536, MP3_CAP_GROUP_GENRE=131072, MP3_CAP_RANDOM_ALBUMS=262144, MP3_CAP_TRACK_HISTORY=524288, MP3_CAP_TRACK_HISTORY_BATCH=1048576
};
enum MP3PlaybackModeV1 {
  MP3_STATE_STOPPED=0, MP3_STATE_STARTING=1, MP3_STATE_PLAYING=2, MP3_STATE_PAUSED=3
};
enum MP3EventKindV1 {
  MP3_EVENT_STATE=1, MP3_EVENT_TRACK=2, MP3_EVENT_QUEUE=3,
  MP3_EVENT_SEEK=4, MP3_EVENT_SCAN=5, MP3_EVENT_LIBRARY=6, MP3_EVENT_LYRICS=7
};
enum MP3ScanStateV1 {
  MP3_SCAN_IDLE=0, MP3_SCAN_RUNNING=1, MP3_SCAN_COMPLETE=2,
  MP3_SCAN_CANCELLED=3, MP3_SCAN_FAILED=4
};
enum MP3ControlActionV1 {
  MP3_CONTROL_PLAY=1, MP3_CONTROL_PAUSE=2, MP3_CONTROL_STOP=3,
  MP3_CONTROL_NEXT=4, MP3_CONTROL_PREVIOUS=5, MP3_CONTROL_SEEK_RELATIVE=6,
  MP3_CONTROL_SET_LOOP=7, MP3_CONTROL_SET_SHUFFLE=8
};
enum MP3ControlResultV1 {
  MP3_CONTROL_ACCEPTED=0, MP3_CONTROL_INACTIVE=1,
  MP3_CONTROL_INVALID=2, MP3_CONTROL_WRONG_THREAD=3
};
struct MP3CapabilitiesV1 {
  uint32_t size, flags;
};
struct MP3PlaybackStateV1 {
  uint32_t size, mode;
  uint64_t sequence, queueRevision, libraryRevision;
  int64_t trackId; // zero for classic/stream tracks; catalog-local ID otherwise
  int32_t positionMs, durationMs; // snapshot at last change, not a clock
  int32_t selected, count; // one-based selected queue row, zero if absent
  uint32_t loop, shuffle, stream, scan;
  char title[256], artist[256], filename[1024];
};
struct MP3PlaybackControlV1 {
  uint32_t size, action;
  int32_t seconds; // relative seek (-3600..3600), or loop/shuffle value (0/1)
  uint32_t result; // accepted is not a promise of successful decode
};
// Broadcast through cPluginManager::CallAllServices on the VDR main thread.
// Read only; pointer valid only during Service(). Copy before returning.
// A sequence gap means bounded queue overflow: obtain a fresh state snapshot.
struct MP3EventV1 {
  uint32_t size, kind;
  MP3PlaybackStateV1 state;
};

// Read the native queue in insertion order, not shuffled playback order.
// A page is copied under the queue owner's lock. Revision changes on replace/
// append; selected is one-based and can change independently. No filenames.
// Each call returns a current page, not a transaction spanning pages.
enum { MP3_QUEUE_PAGE_MAX=12 };
struct MP3QueueRowV1 {
  int64_t trackId; // zero for non-catalog tracks
  uint32_t position; // one-based queue position, not a catalog identity
  char title[256], artist[256], album[256];
};
struct MP3QueuePageV1 {
  uint32_t size, offset, limit, status;
  uint64_t revision;
  uint32_t selected, total, count;
  MP3QueueRowV1 rows[MP3_QUEUE_PAGE_MAX];
};

// Current catalog track lyrics, requested on demand. The existing native
// lyrics worker owns resolution, cancellation, local/online preferences.
// The result is a page of complete lines; no filename or path is accepted.
// state: 0 no matching track, 1 pending, 2 ready (kind may be missing).
// kind: 0 missing, 1 plain, 2 timed, 3 invalid, 4 instrumental.
// origin: 0 none, 1 LRC, 2 embedded, 3 TXT, 4 online.
enum { MP3_LYRICS_PAGE_MAX=12, MP3_LYRICS_LINE_MAX=8192 };
struct MP3LyricsLineV1 {
  int32_t timeMs; // -1 for plain text
  char text[MP3_LYRICS_LINE_MAX+1];
};
struct MP3LyricsPageV1 {
  uint32_t size,offset,limit,status;
  int64_t trackId; // expected current catalog track, positive
  uint64_t revision;
  uint32_t state,kind,origin,total,count;
  MP3LyricsLineV1 lines[MP3_LYRICS_PAGE_MAX];
};

// Asynchronous catalog API. Submit on the main thread; one independent
// service request can be outstanding. Results arrive as a broadcast, not a
// polling endpoint. Copy result rows inside the callback. Request and result
// strings are UTF-8, NUL terminated; long display values may be truncated.
// Use exact source/album/albumArtist identities, not display truncations.
// MP3_CAP_FILTERED_ALBUMS: ALBUMS queries may supply artist; matches either
// track artist or effective album artist and returns complete release counts.
// MP3_CAP_GROUP_GENRE: ARTISTS and ALBUMS accept genre; album matches
// retain complete release identity/count. MP3_CAP_RANDOM_ALBUMS: opt-in
// RANDOM_ALBUMS returns one non-paginated sample of distinct album groups.
// MP3_CAP_ALBUM_ARTWORK_ID: ALBUMS queries may opt in with
// MP3_CATALOG_ALBUM_ARTWORK_ID. A matching row flag makes row.id the track
// ID of the native album artwork candidate, not an album identity.
// Without the opt-in flag album row.id remains zero; use the exact album tuple
// for album playback, and the returned track ID for MP3-CatalogArtwork-v1.
// MP3_CAP_ALBUM_SOURCE_ALIAS: opt-in ALBUMS rows use an opaque source
// alias and set MP3_CATALOG_ALBUM_SOURCE_ALIAS only for an exact album
// title/artist. TRACKS accepts the alias with EXACT_ALBUM_ARTIST and album
// to resolve the native group on the catalog worker. Missing aliases return
// an empty page. Legacy queries and all struct layouts remain unchanged.
// MP3_CAP_EXACT_TRACK_QUERY: TRACK_BY_ID accepts a positive trackId,
// limit=1, offset=0 and no other filters or flags. Returns zero or one
// native catalog row; it does not authorize or open the referenced file.
// LOCAL_SOURCE on a TRACK_BY_ID row means source is the configured local
// root and path is its complete relative track path. Without it both fields
// are empty. Consumers must independently validate and open the file.
// TRACK_AUDIO has identical exact-ID and source semantics. Only for this
// opt-in kind, durationMs/count carry track/album peak millionths, disc/number
// carry track/album gain millidecibels. Presence flags distinguish zero gain
// from absent tags. All other row fields and v1 struct sizes are unchanged.
// MP3_CAP_TRACK_HISTORY: TRACK_HISTORY is an exact metadata-only track
// projection. It never returns a source path or relative file path. Where
// available, source is the native opaque album source alias, albumArtist is
// the effective album artist, and ALBUM_SOURCE_ALIAS marks exact identity.
enum MP3CatalogKindV1 {
  MP3_CATALOG_TRACKS=1, MP3_CATALOG_ARTISTS=2, MP3_CATALOG_ALBUMS=3,
  MP3_CATALOG_GENRES=4, MP3_CATALOG_PLAYLISTS=5,
  MP3_CATALOG_TRACK_BY_ID=6, // opt-in exact catalog read; no playback mutation
  MP3_CATALOG_TRACK_AUDIO=7, // exact source and ReplayGain, opt-in field semantics
  MP3_CATALOG_TRACK_HISTORY=8, // exact metadata and opaque album identity
  MP3_CATALOG_TRACK_HISTORY_BATCH=9 // bounded ordered metadata-only history
};
enum MP3CatalogStatusV1 {
  MP3_CATALOG_ACCEPTED=0, MP3_CATALOG_DISABLED=1, MP3_CATALOG_INVALID=2,
  MP3_CATALOG_BUSY=3, MP3_CATALOG_WRONG_THREAD=4, MP3_CATALOG_FAILED=5
};
enum MP3CatalogFlagsV1 {
  MP3_CATALOG_EXACT_ALBUM_ARTIST=1, MP3_CATALOG_FAVORITES_ONLY=2,
  MP3_CATALOG_SUPPORTS_FAVORITES=4, MP3_CATALOG_SUPPORTS_PLAYLISTS=8,
  MP3_CATALOG_MORE=16, MP3_CATALOG_TRUNCATED=32,
  MP3_CATALOG_ALBUM_ARTWORK_ID=64, MP3_CATALOG_ALBUM_SOURCE_ALIAS=128,
  MP3_CATALOG_LOCAL_SOURCE=256,
  MP3_CATALOG_TRACK_GAIN=512, MP3_CATALOG_TRACK_PEAK=1024,
  MP3_CATALOG_ALBUM_GAIN=2048, MP3_CATALOG_ALBUM_PEAK=4096,
  MP3_CATALOG_RANDOM_ALBUMS=8192 // request only; Albums, offset zero, one sample
};
struct MP3CatalogQueryV1 {
  uint32_t size, kind, flags, limit, offset;
  union { int64_t playlistId; int64_t trackId; }; // trackId only for exact track kinds
  char source[4096], artist[1024], album[1024], albumArtist[1024], genre[1024], search[1024];
  uint64_t requestId; // set by provider only on acceptance
  uint32_t status;
};
struct MP3CatalogRowV1 {
  int64_t id, durationMs, count;
  uint32_t flags, favorite;
  int32_t disc, number, year;
  char source[4096], path[4096], title[1024], artist[1024], album[1024], albumArtist[1024], genre[1024];
};
// MP3-CatalogResult-v1: main-thread broadcast; rows owned by provider
// and valid only during the synchronous service call.
struct MP3CatalogResultV1 {
  uint32_t size, kind, status, flags, count;
  uint64_t requestId;
  const MP3CatalogRowV1 *rows;
  char error[256];
};


// Optional read-only service pair, independent of VDR MainThreadHook.
// Submit uses MP3CatalogQueryV1, limited to 12 metadata rows; Take writes
// into the caller's row storage (ready: 0 pending, 1 complete, 2 invalid).
// Cancel retires an exact outstanding request. Metadata submit has no playback/source operation.
// MP3-CatalogSourceReadSubmit-v1 separately opts in to exact kinds 6/7,
// limit 1, same Take/Cancel ABI. Only configured non-mount local roots
// are returned; missing/unconfigured sources carry no path. No playback mutation.
// Ordered exact history IDs, no source path, same direct take/cancel owner.
struct MP3CatalogHistoryBatchV1 {
  uint32_t size,count;
  int64_t trackIds[12];
  uint64_t requestId;
  uint32_t status;
};
struct MP3CatalogReadTakeV1 {
  uint32_t size, capacity, ready;
  uint64_t requestId;
  MP3CatalogResultV1 result;
  MP3CatalogRowV1 *rows;
};
struct MP3CatalogReadCancelV1 {
  uint32_t size;
  uint64_t requestId;
};

// Submit a playback request by catalog identity. enqueue=0 replaces the
// current MP3 queue; enqueue=1 appends. With MP3_CAP_ALBUM_ALIAS_PLAY,
// MP3_PLAY_ALBUM_ALIAS accepts the catalog's opaque source alias instead of
// the native source path; album and effective album artist remain exact.
// Result acknowledges queue admission,
// not decoder success. Track playback events separately report actual start.
enum MP3CatalogPlayKindV1 {
  MP3_PLAY_TRACK=1, MP3_PLAY_ALBUM=2, MP3_PLAY_PLAYLIST=3, MP3_PLAY_ALBUM_ALIAS=4
};
struct MP3CatalogPlayV1 {
  uint32_t size, kind, enqueue, status;
  int64_t id; // track or playlist ID; zero for album
  char source[4096], album[1024], albumArtist[1024];
  uint64_t requestId;
};
struct MP3CatalogPlayResultV1 {
  uint32_t size, status, count;
  uint64_t requestId;
  char error[256];
};
// Edit completion is asynchronous. One accepted write at a time, sharing
// the existing native edit worker so it cannot race OSD edit admission.
enum MP3CatalogEditKindV1 {
  MP3_EDIT_FAVORITE=1, MP3_EDIT_CREATE_PLAYLIST=2, MP3_EDIT_APPEND_BY_NAME=3,
  MP3_EDIT_REMOVE_TRACK=4, MP3_EDIT_RENAME_PLAYLIST=5, MP3_EDIT_DELETE_PLAYLIST=6,
  MP3_EDIT_MOVE_UP=7, MP3_EDIT_MOVE_DOWN=8
};
struct MP3CatalogEditV1 {
  uint32_t size, kind, favorite, status;
  int64_t trackId, playlistId;
  char name[256];
  uint64_t requestId;
};
struct MP3CatalogEditResultV1 {
  uint32_t size, status;
  uint64_t requestId;
  char error[256];
};

// Optional local artwork service, asynchronous, maximum preview 512x512.
// trackId is resolved by the provider; consumers never pass arbitrary paths.
// A successful result with bytes=0 means no usable image/converter.
struct MP3CatalogArtworkV1 {
  uint32_t size,status;
  int64_t trackId;
  uint64_t requestId;
};
struct MP3CatalogArtworkResultV1 {
  uint32_t size,status,bytes;
  int64_t trackId;
  uint64_t requestId;
  const unsigned char *png; // borrowed until the callback returns
};
// Optional external catalog artwork read: caller owns bounded PNG storage.
struct MP3CatalogArtworkReadTakeV1 {
  uint32_t size, capacity, ready, status, bytes;
  int64_t trackId;
  uint64_t requestId;
  unsigned char *png;
};
struct MP3CatalogArtworkReadCancelV1 {
  uint32_t size;
  uint64_t requestId;
};
enum MP3ScanActionV1 { MP3_SCAN_INCREMENTAL=1, MP3_SCAN_FULL=2, MP3_SCAN_CANCEL=3 };
struct MP3CatalogScanV1 {
  uint32_t size,action,status;
};

#endif //___SERVICE_H
