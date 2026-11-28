// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-resample.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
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
  std::puts("streaming resampling: exact counts, block invariance, signed interpolation and reset passed");
}
