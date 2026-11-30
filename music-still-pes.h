// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_STILL_PES_H
#define VDR_MP3_MUSIC_STILL_PES_H
#include <algorithm>
#include <cstddef>
#include <vector>

namespace mp3library {
// VDR StillPicture accepts PES or TS, not a raw MPEG elementary stream.
// Use bounded, explicit MPEG-2 video PES packets without timestamps; a
// still image has no playback clock. Never split the initial sequence
// header. Packet length includes the three optional-header bytes.
inline std::vector<unsigned char> StillVideoPes(const std::vector<unsigned char> &es) {
  constexpr std::size_t maxPayload=65535-3;
  std::vector<unsigned char> pes;
  if(es.empty()) return pes;
  pes.reserve(es.size()+9*((es.size()+maxPayload-1)/maxPayload));
  for(std::size_t offset=0;offset<es.size();) {
    const std::size_t n=std::min(maxPayload,es.size()-offset);
    const unsigned length=static_cast<unsigned>(n+3);
    const unsigned char header[]={0,0,1,0xe0,static_cast<unsigned char>(length>>8),
      static_cast<unsigned char>(length),0x80,0,0};
    pes.insert(pes.end(),header,header+sizeof(header));
    pes.insert(pes.end(),es.begin()+offset,es.begin()+offset+n);
    offset+=n;
  }
  return pes;
}
}
#endif
