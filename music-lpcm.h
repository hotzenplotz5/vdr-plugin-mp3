// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_LPCM_H
#define VDR_MP3_MUSIC_LPCM_H
#include <cstdint>
#include <cstddef>
#include <algorithm>
namespace mp3audio {
// Two stereo frames form a 12-byte DVD LPCM group. The four signed
// high words precede the four low bytes, in chronological L/R order.
inline void PackLpcm24Pair(unsigned char *out, const std::int32_t (&samples)[4]) {
  for(unsigned i=0;i<4;++i) {
    const auto value=static_cast<std::uint32_t>(samples[i]);
    out[2*i]=static_cast<unsigned char>(value>>16);
    out[2*i+1]=static_cast<unsigned char>(value>>8);
    out[8+i]=static_cast<unsigned char>(value);
  }
}
inline unsigned Lpcm24Frames(unsigned available,unsigned bytes) {
  return std::min(available,bytes/6U)&~1U;
}
}
#endif
