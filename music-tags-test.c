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
  properties.insert("REPLAYGAIN_TRACK_GAIN",TagLib::StringList("-6.02 dB"));
  properties.insert("REPLAYGAIN_TRACK_PEAK",TagLib::StringList("0.75"));
  properties.insert("REPLAYGAIN_ALBUM_GAIN",TagLib::StringList("+3.0 dB"));
  properties.insert("REPLAYGAIN_ALBUM_PEAK",TagLib::StringList("1.25"));
  ApplyMusicTags(properties,track);
  assert(track.replayGain.trackGain.valid && track.replayGain.trackGain.value==-6.02);
  assert(track.replayGain.trackPeak.valid && track.replayGain.trackPeak.value==0.75);
  assert(track.replayGain.albumGain.valid && track.replayGain.albumGain.value==3);
  assert(track.replayGain.albumPeak.valid && track.replayGain.albumPeak.value==1.25);
  assert(ParseR128Gain("-1536").valid && ParseR128Gain("-1536").value==-6);
  assert(ParseR128Gain("+00000").valid && ParseR128Gain("0").value==0);
  assert(!ParseR128Gain(" 0").valid && !ParseR128Gain("1.0").valid);
  assert(!ParseR128Gain("32768").valid && !ParseR128Gain("-32769").valid);
  properties.insert("R128_TRACK_GAIN",TagLib::StringList("-1536"));
  properties.insert("R128_ALBUM_GAIN",TagLib::StringList("-3072"));
  ApplyMusicTags(properties,track,true);
  assert(track.replayGain.trackGain.value==-6 && track.replayGain.albumGain.value==-12);
  assert(!track.replayGain.trackPeak.valid && !track.replayGain.albumPeak.valid);
  ApplyMusicTags(properties,track,false);
  assert(track.replayGain.trackGain.value==-6.02);
  if(argc>1) {
    Track fixture;
    assert(ReadMusicTags(argv[1],fixture));
    assert(fixture.title=="Grüße = Test");
    assert(fixture.artist=="Künstler");
    assert(fixture.album=="Sampler");
    assert(fixture.albumArtist=="Various Artists");
    assert(fixture.genre=="Jazz");
    assert(fixture.number==3 && fixture.disc==2 && fixture.year==2024);
    // Opus may use R128 tags instead; conventional ReplayGain tags are
    // explicitly verified for the MP3, FLAC and Vorbis fixtures.
    const std::string name=argv[1];
    if(name.size()>=5 && name.substr(name.size()-5)==".opus") {
      assert(fixture.replayGain.trackGain.valid && fixture.replayGain.trackGain.value==-6);
      assert(fixture.replayGain.albumGain.valid && fixture.replayGain.albumGain.value==-12);
      assert(!fixture.replayGain.trackPeak.valid && !fixture.replayGain.albumPeak.valid);
    } else {
      assert(fixture.replayGain.trackGain.valid && fixture.replayGain.trackGain.value==-6);
      assert(fixture.replayGain.trackPeak.valid && fixture.replayGain.trackPeak.value==0.8);
      assert(fixture.replayGain.albumGain.valid && fixture.replayGain.albumGain.value==-3);
      assert(fixture.replayGain.albumPeak.valid && fixture.replayGain.albumPeak.value==0.9);
    }
    std::cout<<"music tags fixture passed: "<<argv[1]<<std::endl;
  } else {
    std::cout<<"music tags regression test passed"<<std::endl;
  }
}
