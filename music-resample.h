// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_RESAMPLE_H
#define VDR_MP3_MUSIC_RESAMPLE_H
#include <cstdint>
#include <cstddef>
#include <algorithm>
#include <array>
#include <limits>
#ifdef HAVE_MUSIC_SWRESAMPLE
extern "C" {
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}
#endif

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

// Optional filtered PCM conversion; retain the established linear path
// when the library is absent or initialization fails. Do not silently
// switch algorithms after accepting input, which would lose filter history.
template<class Sample,std::size_t Capacity> class QualityResampler {
  LinearResampler<Sample,Capacity> linear;
  unsigned inputRate=0,outputRate=0;
  bool failed=false,finished=false;
#ifdef HAVE_MUSIC_SWRESAMPLE
  SwrContext *context=nullptr;
  std::uint64_t inputCount=0,outputCount=0;
  std::int32_t last=0;
  std::array<std::int32_t,Capacity/6> input{};
  std::array<std::int32_t,Capacity> converted{};
  std::array<Sample,Capacity> result{};
  std::size_t used=0;

  bool InitFiltered() {
    context=swr_alloc();
    if(context &&
       av_opt_set(context,"in_chlayout","mono",0)>=0 &&
       av_opt_set(context,"out_chlayout","mono",0)>=0 &&
       av_opt_set(context,"in_sample_fmt","s32",0)>=0 &&
       av_opt_set(context,"out_sample_fmt","s32",0)>=0 &&
       av_opt_set_int(context,"in_sample_rate",inputRate,0)>=0 &&
       av_opt_set_int(context,"out_sample_rate",outputRate,0)>=0 &&
       swr_init(context)>=0) return true;
    swr_free(&context);
    return false;
  }
  std::uint64_t Target() const {
    // Exact ceil(inputCount * outputRate / inputRate).
    return (inputCount/inputRate)*outputRate+
      ((inputCount%inputRate)*outputRate+inputRate-1)/inputRate;
  }
  int Convert(const std::int32_t *samples,int count,int capacity) {
    const std::uint8_t *in[]={reinterpret_cast<const std::uint8_t *>(samples)};
    std::uint8_t *out[]={reinterpret_cast<std::uint8_t *>(converted.data())};
    return swr_convert(context,out,capacity,in,count);
  }
  unsigned Error() { failed=true; used=0; return 0; }
#endif
public:
  QualityResampler() = default;
  QualityResampler(const QualityResampler &) = delete;
  QualityResampler &operator=(const QualityResampler &) = delete;
  ~QualityResampler() { Reset(); }
  void Reset() {
#ifdef HAVE_MUSIC_SWRESAMPLE
    swr_free(&context);
    inputCount=outputCount=0; last=0; used=0;
#endif
    linear.Reset(); inputRate=outputRate=0; failed=finished=false;
  }
  bool SetInputRate(unsigned in,unsigned out) {
    if(in<8000 || !out || static_cast<std::uint64_t>(in)>6ULL*out ||
       static_cast<std::uint64_t>(out)>6ULL*in || in==out) {
      Reset(); return false;
    }
    if(inputRate==in && outputRate==out && !finished) return true;
    Reset(); inputRate=in; outputRate=out;
#ifdef HAVE_MUSIC_SWRESAMPLE
    if(in<=static_cast<unsigned>(std::numeric_limits<int>::max()) &&
       out<=static_cast<unsigned>(std::numeric_limits<int>::max()) &&
       InitFiltered()) return true;
#endif
    return linear.SetInputRate(in,out);
  }
  bool Filtered() const {
#ifdef HAVE_MUSIC_SWRESAMPLE
    return context!=nullptr;
#else
    return false;
#endif
  }
  bool Failed() const { return failed; }
  // Match both stereo channels before processing their first samples.
  bool UseLinear() {
#ifdef HAVE_MUSIC_SWRESAMPLE
    if(context) {
      if(inputCount) return false;
      swr_free(&context);
      return linear.SetInputRate(inputRate,outputRate);
    }
#endif
    return true;
  }
  unsigned ResampleBlock(unsigned count,const Sample *samples) {
    if(!inputRate || failed || finished || !count) return 0;
    if(!samples || static_cast<std::uint64_t>(count)*6>Capacity) {
      failed=true; return 0;
    }
#ifdef HAVE_MUSIC_SWRESAMPLE
    if(context) {
      used=0;
      // Preserve signed decoder fixed-point scale, without 16-bit intermediate.
      for(unsigned i=0;i<count;++i) {
        const auto value=static_cast<std::int64_t>(samples[i]);
        input[i]=static_cast<std::int32_t>(std::max<std::int64_t>(
          std::numeric_limits<std::int32_t>::min(),std::min<std::int64_t>(
          std::numeric_limits<std::int32_t>::max(),value)));
      }
      last=input[count-1]; inputCount+=count;
      const int n=Convert(input.data(),static_cast<int>(count),static_cast<int>(Capacity));
      if(n<0 || static_cast<std::uint64_t>(n)>Target()-outputCount) return Error();
      for(int i=0;i<n;++i) result[i]=static_cast<Sample>(converted[i]);
      used=static_cast<std::size_t>(n); outputCount+=used;
      return static_cast<unsigned>(used);
    }
#endif
    return linear.ResampleBlock(count,samples);
  }
  unsigned Finish() {
    if(finished || failed || !inputRate) return 0;
    finished=true;
#ifdef HAVE_MUSIC_SWRESAMPLE
    if(context) {
      used=0;
      if(!inputCount) return 0;
      const auto remaining=Target()-outputCount;
      if(remaining>Capacity) return Error();
      // Extend the last input sample like the legacy EOF contract.
      // A regular null-input flush can yield no output on short streams.
      // Explicit edge padding supplies lookahead, and only the exact
      // real-input duration is emitted.
      std::array<std::int32_t,64> edge;
      edge.fill(last);
      for(unsigned attempt=0;used<remaining && attempt<8;++attempt) {
        const int n=Convert(edge.data(),static_cast<int>(edge.size()),
                            static_cast<int>(remaining-used));
        if(n<0) return Error();
        for(int i=0;i<n;++i) result[used++]=static_cast<Sample>(converted[i]);
      }
      if(used!=remaining) return Error();
      outputCount+=used;
      return static_cast<unsigned>(used);
    }
#endif
    return linear.Finish();
  }
  const Sample *Resampled() const {
#ifdef HAVE_MUSIC_SWRESAMPLE
    if(context) return result.data();
#endif
    return linear.Resampled();
  }
};
}
#endif
