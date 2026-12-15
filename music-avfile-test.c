// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-avfile.h"
#include <cassert>
#include <cstdio>
int main(int argc,char **argv) {
  assert(argc==4);
  mp3audio::LocalAvFile file;
  assert(file.Open(argv[1]));
  assert(file.rate==48000 && file.channels==2);
  // Raw ADTS has no portable container title tag.
  if(strcmp(argv[3],"adts")) assert(file.Tag("title") && !strcmp(file.Tag("title"),"AV fixture"));
  std::vector<int32_t> expected;
  FILE *in=fopen(argv[2],"rb");assert(in);
  int32_t sample;
  while(fread(&sample,sizeof(sample),1,in)==1) expected.push_back(sample);
  fclose(in);
  std::vector<int32_t> decoded;
  int32_t block[2*1152];
  int got;
  while((got=file.Read(block,1152))>0) decoded.insert(decoded.end(),block,block+got*2);
  assert(got==0 && decoded==expected);
  // ALAC is lossless; require exact timestamp seek and the remaining samples.
  if(!strcmp(argv[3],"alac")) {
    mp3audio::LocalAvFile seek;
    assert(seek.Open(argv[1]) && seek.Seek(73111));
    decoded.clear();
    while((got=seek.Read(block,257))>0) decoded.insert(decoded.end(),block,block+got*2);
    assert(got==0 && decoded==std::vector<int32_t>(expected.begin()+2*73111,expected.end()));
  }
  assert(!file.Open("https://example.invalid/audio.m4a"));
  std::printf("LOCAL_AV_DECODE=PASS codec=%s frames=%zu\n",argv[3],decoded.size()/2);
}
