// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-resample.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cmath>
#include <vector>

static std::vector<int> Convert(const std::vector<int> &input,unsigned in,unsigned out,unsigned block) {
  mp3audio::LinearResampler<int,8192> resampler;
  std::vector<int> result;
  for(std::size_t pos=0;pos<input.size();) {
    assert(resampler.SetInputRate(in,out));
    const unsigned count=std::min<unsigned>(block,input.size()-pos);
    const unsigned n=resampler.ResampleBlock(count,input.data()+pos);
    result.insert(result.end(),resampler.Resampled(),resampler.Resampled()+n);
    pos+=count;
  }
  const unsigned tail=resampler.Finish();
  result.insert(result.end(),resampler.Resampled(),resampler.Resampled()+tail);
  assert(!resampler.Finish());
  assert(result.size()==(input.size()*out+in-1)/in);
  return result;
}
static std::vector<int> ConvertQuality(const std::vector<int> &input,unsigned in,unsigned out,unsigned block,bool forceLinear=false) {
  mp3audio::QualityResampler<int,8192> resampler;
  std::vector<int> result;
  assert(resampler.SetInputRate(in,out));
#ifdef HAVE_MUSIC_SWRESAMPLE
  assert(resampler.Filtered());
#else
  assert(!resampler.Filtered());
#endif
  if(forceLinear) assert(resampler.UseLinear());
  for(std::size_t pos=0;pos<input.size();) {
    assert(resampler.SetInputRate(in,out));
    const unsigned count=std::min<unsigned>(block,input.size()-pos);
    const unsigned n=resampler.ResampleBlock(count,input.data()+pos);
    assert(!resampler.Failed());
    result.insert(result.end(),resampler.Resampled(),resampler.Resampled()+n);
    pos+=count;
  }
  const unsigned tail=resampler.Finish();
  assert(!resampler.Failed());
  result.insert(result.end(),resampler.Resampled(),resampler.Resampled()+tail);
  assert(!resampler.Finish());
  assert(result.size()==(input.size()*out+in-1)/in);
  return result;
}
#ifdef HAVE_MUSIC_SWRESAMPLE
static double ToneAmplitude(const std::vector<int> &samples,unsigned rate,unsigned hz) {
  const double tau=2*std::acos(-1.0);
  double re=0,im=0;
  // Measure the middle second, excluding filter edges.
  for(unsigned i=rate/2;i<3*rate/2;++i) {
    const double phase=tau*hz*i/rate;
    re+=samples[i]*std::cos(phase);
    im+=samples[i]*std::sin(phase);
  }
  return 2*std::sqrt(re*re+im*im)/rate;
}
static std::vector<int> Tone(unsigned rate,unsigned hz) {
  std::vector<int> samples(2*rate);
  for(unsigned i=0;i<samples.size();++i)
    samples[i]=static_cast<int>(std::lround(134217728.0*std::sin(2*std::acos(-1.0)*hz*i/rate)));
  return samples;
}
static void TestFilteredQuality() {
  const auto high=Tone(96000,30000);
  const auto old=Convert(high,96000,48000,1152);
  const auto filtered=ConvertQuality(high,96000,48000,1152);
  const double oldAlias=ToneAmplitude(old,48000,18000);
  const double alias=ToneAmplitude(filtered,48000,18000);
  assert(oldAlias>1.3e8 && alias<oldAlias/1000); // at least 60 dB suppression
  const auto treble=Tone(44100,18000);
  const double oldTreble=ToneAmplitude(Convert(treble,44100,48000,1152),48000,18000);
  const double newTreble=ToneAmplitude(ConvertQuality(treble,44100,48000,1152),48000,18000);
  assert(oldTreble<1.0e8 && newTreble>1.26e8 && newTreble<1.42e8);
  const auto bass=Tone(44100,1000);
  const double newBass=ToneAmplitude(ConvertQuality(bass,44100,48000,1152),48000,1000);
  assert(newBass>1.33e8 && newBass<1.35e8);
  std::printf("filtered resampling: alias suppression %.2f dB; treble %.2f dB; 1 kHz %.2f dB\n",
    20*std::log10(std::max(alias,1.0)/oldAlias),
    20*std::log10(newTreble/134217728.0),20*std::log10(newBass/134217728.0));
}
#endif
int main() {
  const std::vector<int> tiny={-100,100};
  assert((Convert(tiny,24000,48000,1)==std::vector<int>{-100,0,100,100}));
  std::vector<int> input;
  for(int i=0;i<10007;++i) input.push_back((i%173)*800-67000);
  for(unsigned rate:{8000U,22050U,24000U,44100U,88200U,96000U}) {
    const auto expected=Convert(input,rate,48000,1152);
    for(unsigned block:{1U,7U,80U,576U}) assert(Convert(input,rate,48000,block)==expected);
  }
  mp3audio::LinearResampler<int,8192> resampler;
  assert(resampler.SetInputRate(44100,48000));
  resampler.ResampleBlock(2,tiny.data());
  resampler.Reset();
  assert(resampler.SetInputRate(24000,48000));
  assert(resampler.ResampleBlock(2,tiny.data())==2);
  assert(resampler.Resampled()[0]==-100 && resampler.Resampled()[1]==0);
  assert(!resampler.SetInputRate(48000,48000));
  assert(!resampler.Finish());
  for(unsigned rate:{8000U,11025U,22050U,24000U,32000U,44100U,88200U,96000U,192000U,288000U}) {
    for(unsigned length:{1U,2U,7U,31U,63U,10007U}) {
      const std::vector<int> shortInput(input.begin(),input.begin()+length);
      const auto expected=ConvertQuality(shortInput,rate,48000,1152);
      for(unsigned block:{1U,7U,80U,576U})
        assert(ConvertQuality(shortInput,rate,48000,block)==expected);
      assert(ConvertQuality(shortInput,rate,48000,80,true)==Convert(shortInput,rate,48000,80));
    }
  }
  mp3audio::QualityResampler<int,8192> quality;
  assert(quality.SetInputRate(44100,48000));
  quality.ResampleBlock(2,tiny.data());
  quality.Reset();
  assert(quality.SetInputRate(24000,48000));
  const unsigned first=quality.ResampleBlock(2,tiny.data());
  std::vector<int> afterReset(quality.Resampled(),quality.Resampled()+first);
  const unsigned last=quality.Finish();
  afterReset.insert(afterReset.end(),quality.Resampled(),quality.Resampled()+last);
  assert(afterReset==ConvertQuality(tiny,24000,48000,1));
  assert(!quality.SetInputRate(48000,48000));
  assert(!quality.Finish());
#ifdef HAVE_MUSIC_SWRESAMPLE
  TestFilteredQuality();
#endif
  std::puts("streaming resampling: exact counts, block invariance, signed interpolation and reset passed");
}
