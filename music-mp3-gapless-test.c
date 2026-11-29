// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-mp3-gapless.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <fstream>
#include <iterator>
using namespace mp3audio;

int main(int argc,char **argv) {
  std::vector<unsigned char> frame(417,0);
  frame[0]=0xff; frame[1]=0xfb; frame[2]=0x90; frame[3]=0x00;
  std::memcpy(frame.data()+36,"Info",4);
  frame[43]=15; frame[47]=85;
  const unsigned encoder=36+8+4+4+100+4;
  std::memcpy(frame.data()+encoder,"LAME3.100",9);
  frame[encoder+21]=0x24; frame[encoder+22]=0x05; frame[encoder+23]=0x10;
  auto info=ParseMp3Gapless(frame.data(),frame.size());
  assert(info.valid && info.frames==85 && info.first==1105 && info.end==97153);
  assert(info.Samples()==96048);
  unsigned off=0,count=0;
  Mp3AudibleSpan(info,0,1152,off,count);
  assert(off==1105 && count==47);
  Mp3AudibleSpan(info,84,1152,off,count);
  assert(off==0 && count==385);
  Mp3AudibleSpan(info,85,1152,off,count);
  assert(!count);
  for(std::size_t n=0;n<encoder+24;++n) assert(!ParseMp3Gapless(frame.data(),n).valid);
  frame[encoder+23]=0; frame[encoder+22]=0;
  assert(!ParseMp3Gapless(frame.data(),frame.size()).valid);
  frame[encoder+23]=0x10; frame[encoder+22]=0x05;
  frame[43]=0; assert(!ParseMp3Gapless(frame.data(),frame.size()).valid);
  if(argc==2) {
    std::ifstream input(argv[1],std::ios::binary);
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(input)),{});
    std::size_t pos=0;
    if(bytes.size()>=10 && !std::memcmp(bytes.data(),"ID3",3))
      pos=10+(std::size_t(bytes[6])<<21)+(std::size_t(bytes[7])<<14)+(std::size_t(bytes[8])<<7)+bytes[9];
    assert(pos<bytes.size());
    const auto real=ParseMp3Gapless(bytes.data()+pos,bytes.size()-pos);
    assert(real.valid && real.Samples()==96048);
    std::puts("real LAME-style MP3 tag audible sample count passed");
  }
  std::puts("MP3 gapless metadata and frame trim boundary regression passed");
}
