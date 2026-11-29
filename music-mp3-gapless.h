// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_MP3_GAPLESS_H
#define VDR_MP3_MUSIC_MP3_GAPLESS_H
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <algorithm>

namespace mp3audio {
struct Mp3Gapless {
  bool valid=false;
  unsigned samplesPerFrame=0;
  std::uint64_t first=0,end=0;
  std::uint32_t frames=0;
  std::uint64_t Samples() const { return valid?end-first:0; }
};
inline std::uint32_t ReadBE32(const unsigned char *p) {
  return (std::uint32_t(p[0])<<24)|(std::uint32_t(p[1])<<16)|(std::uint32_t(p[2])<<8)|p[3];
}
// Input is exactly the first complete MPEG Layer III frame (no ID3 bytes).
// Xing/Info frame count excludes the metadata frame itself. The LAME-style
// extension stores encoder delay and padding in two packed 12-bit fields.
// See https://lame.sourceforge.io/tech-FAQ.txt and FFmpeg mp3 demuxer.
inline Mp3Gapless ParseMp3Gapless(const unsigned char *frame,std::size_t length) {
  Mp3Gapless result;
  if(!frame || length<4 || frame[0]!=0xff || (frame[1]&0xe0)!=0xe0 ||
     (frame[1]&6)!=2 || ((frame[1]>>3)&3)==1) return result;
  const bool mpeg1=((frame[1]>>3)&3)==3;
  const bool mono=(frame[3]&0xc0)==0xc0;
  // The conventional Xing marker offset excludes a CRC field (also for
  // LAME's CRC-protected tag frames). Reject anything not at this offset.
  std::size_t pos=4+(mpeg1?(mono?17:32):(mono?9:17));
  if(length<pos+8 || (std::memcmp(frame+pos,"Xing",4) && std::memcmp(frame+pos,"Info",4))) return result;
  const auto flags=ReadBE32(frame+pos+4);
  if(!(flags&1) || (flags&~15U)) return result;
  pos+=8;
  if(length<pos+4) return result;
  const std::uint32_t frames=ReadBE32(frame+pos);
  pos+=4;
  if(flags&2) pos+=4;
  if(flags&4) pos+=100;
  if(flags&8) pos+=4;
  if(length<pos+24 || (!frames) ||
     (std::memcmp(frame+pos,"LAME",4) && std::memcmp(frame+pos,"Lavc",4) &&
      std::memcmp(frame+pos,"Lavf",4))) return result;
  const unsigned delay=(unsigned(frame[pos+21])<<4)|(frame[pos+22]>>4);
  const unsigned padding=((unsigned(frame[pos+22])&15)<<8)|frame[pos+23];
  // MPEG synthesis/decoder delay is 528+1 samples. If the final encoded
  // padding cannot accommodate it, do not guess a partial trim.
  constexpr unsigned decoderDelay=529;
  const unsigned spf=mpeg1?1152:576;
  const std::uint64_t total=std::uint64_t(frames)*spf;
  if(padding<decoderDelay || total<=std::uint64_t(delay)+padding) return result;
  result.valid=true; result.samplesPerFrame=spf; result.frames=frames;
  result.first=delay+decoderDelay; result.end=total-padding+decoderDelay;
  return result;
}
// Frame number is zero-based, excludes the Xing/Info frame. Clip only
// samples outside the declared audible window; safe for seek/restart.
inline void Mp3AudibleSpan(const Mp3Gapless &info,std::uint64_t frameNumber,
                           unsigned length,unsigned &offset,unsigned &count) {
  offset=0; count=length;
  if(!info.valid || !info.samplesPerFrame) return;
  const std::uint64_t start=frameNumber*info.samplesPerFrame;
  if(start>=info.end || start+length<=info.first) { count=0; return; }
  const std::uint64_t first=std::max(start,info.first),end=std::min(start+length,info.end);
  offset=static_cast<unsigned>(first-start); count=static_cast<unsigned>(end-first);
}
}
#endif
