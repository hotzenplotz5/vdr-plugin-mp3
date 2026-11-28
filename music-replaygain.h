// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_REPLAYGAIN_H
#define VDR_MP3_MUSIC_REPLAYGAIN_H
#include <algorithm>
#include <cmath>
#include <locale>
#include <sstream>
#include <string>

namespace mp3library {
struct GainValue {
  bool valid=false;
  double value=0;
};
struct ReplayGain {
  GainValue trackGain,trackPeak,albumGain,albumPeak;
};
inline bool ValidGain(double v,bool peak) {
  return std::isfinite(v) && (peak?(v>0 && v<=64):(v>=-60 && v<=60));
}
inline GainValue GainNumber(double v,bool peak) {
  GainValue result;
  if(ValidGain(v,peak)) { result.valid=true; result.value=v; }
  return result;
}
inline GainValue ParseGain(const std::string &text,bool peak) {
  // Tags use a decimal point regardless of the VDR process locale.
  if(text.size()>64) return GainValue();
  std::istringstream in(text);
  in.imbue(std::locale::classic());
  double value=0;
  if(!(in>>value)) return GainValue();
  std::string suffix,extra;
  if(in>>suffix) {
    if(peak || (suffix!="dB" && suffix!="DB" && suffix!="db") || (in>>extra))
      return GainValue();
  }
  return GainNumber(value,peak);
}
// RFC 7845 section 5.2.1: signed Q7.8 dB relative to OpusHead gain.
// Keep the R128 reference (-23 LUFS), without a hidden +5 dB boost.
// The decoder applies OpusHead gain itself; never add it again here.
inline GainValue ParseR128Gain(const std::string &text) {
  if(text.empty() || text.size()>6) return GainValue();
  std::size_t pos=0;
  const bool negative=text[0]=='-';
  if(negative || text[0]=='+') ++pos;
  if(pos==text.size()) return GainValue();
  int value=0;
  for(;pos<text.size();++pos) {
    if(text[pos]<'0' || text[pos]>'9') return GainValue();
    value=value*10+text[pos]-'0';
    if(value>32768) return GainValue();
  }
  if(!negative && value>32767) return GainValue();
  return GainNumber((negative?-value:value)/256.0,false);
}
enum class GainMode { Legacy=0, Track=1, Album=2, Off=3 };
// Missing album gain falls back to track gain. Never mix an album gain
// with a track peak: preserve the album's relative levels where possible.
inline double ReplayMultiplier(const ReplayGain &tags,GainMode mode) {
  if(mode!=GainMode::Track && mode!=GainMode::Album) return 1.0;
  const bool album=mode==GainMode::Album && tags.albumGain.valid &&
                   ValidGain(tags.albumGain.value,false);
  const GainValue gain=album?tags.albumGain:tags.trackGain;
  const GainValue peak=album?tags.albumPeak:tags.trackPeak;
  if(!gain.valid || !ValidGain(gain.value,false)) return 1.0;
  // Limit amplification without reliable peak metadata. The player also
  // clamps each output sample to prevent overflow on inaccurate tags.
  double multiplier=std::pow(10.0,gain.value/20.0);
  if(peak.valid && ValidGain(peak.value,true))
    multiplier=std::min(multiplier,0.999/peak.value);
  else multiplier=std::min(multiplier,1.0);
  return std::min(multiplier,8.0);
}
}
#endif
