// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_RELEASE_METADATA_H
#define VDR_MP3_MUSIC_RELEASE_METADATA_H
#include <string>
#include <cstdint>
namespace mp3library {
// Supplemental MusicBrainz core data. Never authoritative local tags.
// Release group dates are not the release edition's own date.
struct ReleaseMetadata {
  std::string releaseMbid,releaseGroupMbid,title,artist,releaseDate,firstReleaseDate,country,primaryType,labels,artistMbids;
  int discCount=0,trackCount=0;
  std::int64_t fetched=0;
};
}
#endif
