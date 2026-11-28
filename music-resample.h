// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_RESAMPLE_H
#define VDR_MP3_MUSIC_RESAMPLE_H
#include <cstdint>
#include <cstddef>

// Streaming linear interpolator using an exact rational phase. A block
// boundary is not a discontinuity. One input sample of lookahead is retained
// and Finish extends the last sample only to the exact end of the input.
namespace mp3audio {
template<class Sample,std::size_t Capacity> class LinearResampler {
  unsigned inputRate=0,outputRate=0;
  std::uint64_t phase=0;
  bool havePrevious=false;
  Sample previous=0;
  Sample result[Capacity];
  std::size_t used=0;
  void Interval(Sample next) {
    while(phase<outputRate) {
      const std::int64_t weighted=static_cast<std::int64_t>(previous)*static_cast<std::int64_t>(outputRate-phase)+
        static_cast<std::int64_t>(next)*static_cast<std::int64_t>(phase);
      // Caller bounds the input block and rate ratio so Capacity cannot
      // be reached. Still guard the write against an invalid caller.
      if(used<Capacity) result[used++]=static_cast<Sample>(weighted/outputRate);
      phase+=inputRate;
    }
    phase-=outputRate;
    previous=next;
  }
public:
  void Reset() { inputRate=outputRate=0; phase=0; havePrevious=false; used=0; }
  bool SetInputRate(unsigned in,unsigned out) {
    if(in<8000 || !out || static_cast<std::uint64_t>(in)>6ULL*out ||
       static_cast<std::uint64_t>(out)>6ULL*in || in==out) { Reset(); return false; }
    if(inputRate!=in || outputRate!=out) {
      Reset(); inputRate=in; outputRate=out;
    }
    return true;
  }
  unsigned ResampleBlock(unsigned count,const Sample *samples) {
    used=0;
    if(!inputRate || !samples || static_cast<std::uint64_t>(count)*6>Capacity) return 0;
    for(unsigned i=0;i<count;++i) {
      if(!havePrevious) { previous=samples[i]; havePrevious=true; }
      else Interval(samples[i]);
    }
    return static_cast<unsigned>(used);
  }
  unsigned Finish() {
    used=0;
    if(havePrevious && inputRate) Interval(previous);
    havePrevious=false; phase=0;
    return static_cast<unsigned>(used);
  }
  const Sample *Resampled() const { return result; }
};
}
#endif
