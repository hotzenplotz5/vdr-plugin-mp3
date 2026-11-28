// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <iostream>
#include "music-tags.h"

int main(int argc,char **argv)
{
  using namespace mp3library;
  assert(MusicTagNumber("3/12")==3);
  assert(MusicTagNumber("02")==2);
  assert(MusicTagNumber("3junk")==0);
  assert(MusicTagNumber("1/")==0);
  assert(MusicTagNumber("1/abc")==0);
  assert(MusicTagNumber("99999999999999999999")==0);
  assert(MusicTagYear("2024-03-01")==2024);
  assert(MusicTagYear("2024")==2024);
  assert(MusicTagYear("2024junk")==0);
  assert(MusicTagYear("99")==0);
  Track track;
  track.title="fallback";
  track.year=1999;
  TagLib::PropertyMap properties;
  properties.insert("COMPILATION",TagLib::StringList("1"));
  properties.insert("TITLE",TagLib::StringList("  "));
  ApplyMusicTags(properties,track);
  assert(track.title=="fallback" && track.year==1999);
  assert(track.albumArtist=="Various Artists");
  properties.insert("ALBUMARTIST",TagLib::StringList("Explicit artist"));
  ApplyMusicTags(properties,track);
  assert(track.albumArtist=="Explicit artist");
  if(argc>1) {
    Track fixture;
    assert(ReadMusicTags(argv[1],fixture));
    assert(fixture.title=="Grüße = Test");
    assert(fixture.artist=="Künstler");
    assert(fixture.album=="Sampler");
    assert(fixture.albumArtist=="Various Artists");
    assert(fixture.genre=="Jazz");
    assert(fixture.number==3 && fixture.disc==2 && fixture.year==2024);
    std::cout<<"music tags fixture passed: "<<argv[1]<<std::endl;
  } else {
    std::cout<<"music tags regression test passed"<<std::endl;
  }
}
