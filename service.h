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
  MP3_CAP_EVENTS=4, MP3_CAP_LIBRARY_ENABLED=8
};
enum MP3PlaybackModeV1 {
  MP3_STATE_STOPPED=0, MP3_STATE_STARTING=1, MP3_STATE_PLAYING=2, MP3_STATE_PAUSED=3
};
enum MP3EventKindV1 {
  MP3_EVENT_STATE=1, MP3_EVENT_TRACK=2, MP3_EVENT_QUEUE=3,
  MP3_EVENT_SEEK=4, MP3_EVENT_SCAN=5, MP3_EVENT_LIBRARY=6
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

#endif //___SERVICE_H
