// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_TAGS_H
#define VDR_MP3_MUSIC_TAGS_H

#include <climits>
#include <opusfile.h>
#include <string>
#include <fileref.h>
#include <tfile.h>
#include <tpropertymap.h>
#include "music-library.h"
#include "music-online-id.h"

namespace mp3library {
// Metadata enrichment is independent of decoder selection and the legacy cache.
// Only call this from the catalog worker, never from OSD or playback.
inline std::string MusicTag(const TagLib::PropertyMap &properties, const char *key)
{
  const TagLib::StringList values=properties.value(key);
  for(const auto &value : values) {
    std::string text=value.to8Bit(true);
    for(char &ch : text)
      if(ch=='\0' || ch=='\n' || ch=='\r') ch=' ';
    const std::size_t first=text.find_first_not_of(" \t");
    if(first!=std::string::npos)
      return text.substr(first,text.find_last_not_of(" \t")-first+1);
  }
  return "";
}

// Picard release ID (MUSICBRAINZ_ALBUMID), never recording, artist or
// release-group ID. Ambiguous or malformed values deliberately fail closed.
inline std::string MusicReleaseMbid(const TagLib::PropertyMap &properties) {
  const auto values=properties.value("MUSICBRAINZ_ALBUMID");
  if(values.size()!=1) return "";
  return NormalizeReleaseMbid(values.front().to8Bit(true));
}

inline std::string ReadMusicReleaseMbid(const std::string &path) {
  TagLib::FileRef ref(path.c_str(),false);
  if(ref.isNull() || !ref.file() || !ref.file()->isValid()) return "";
  return MusicReleaseMbid(ref.file()->properties());
}

inline int MusicTagNumber(const std::string &text)
{
  int number=0;
  std::size_t i=0;
  for(; i<text.size() && text[i]>='0' && text[i]<='9'; ++i) {
    const int digit=text[i]-'0';
    if(number>(INT_MAX-digit)/10) return 0;
    number=number*10+digit;
  }
  if(i==0) return 0;
  if(i<text.size()) {
    if(text[i++]!='/' || i==text.size()) return 0;
    for(; i<text.size(); ++i)
      if(text[i]<'0' || text[i]>'9') return 0;
  }
  return number;
}

inline int MusicTagYear(const std::string &text)
{
  if(text.size()<4 || (text.size()>4 && text[4]!='-' && text[4]!='/')) return 0;
  for(std::size_t i=0; i<4; ++i)
    if(text[i]<'0' || text[i]>'9') return 0;
  const int year=MusicTagNumber(text.substr(0,4));
  return year>=1800 && year<=2100 ? year : 0;
}

inline void ApplyMusicTags(const TagLib::PropertyMap &properties, Track &track,bool opus=false)
{
  struct Field { const char *key; std::string Track::*member; };
  const Field fields[]={
    {"TITLE",&Track::title},{"ARTIST",&Track::artist},{"ALBUM",&Track::album},
    {"ALBUMARTIST",&Track::albumArtist},{"GENRE",&Track::genre}
  };
  for(const auto &field : fields) {
    const std::string value=MusicTag(properties,field.key);
    if(!value.empty()) track.*(field.member)=value;
  }
  const std::string compilation=MusicTag(properties,"COMPILATION");
  if(track.albumArtist.empty() && (compilation=="1" || compilation=="true"))
    track.albumArtist="Various Artists";
  const int disc=MusicTagNumber(MusicTag(properties,"DISCNUMBER"));
  const int number=MusicTagNumber(MusicTag(properties,"TRACKNUMBER"));
  int year=MusicTagYear(MusicTag(properties,"DATE"));
  if(!year) year=MusicTagYear(MusicTag(properties,"YEAR"));
  if(disc) track.disc=disc;
  if(number) track.number=number;
  if(year) track.year=year;
  track.replayGain.trackGain=ParseGain(MusicTag(properties,"REPLAYGAIN_TRACK_GAIN"),false);
  track.replayGain.trackPeak=ParseGain(MusicTag(properties,"REPLAYGAIN_TRACK_PEAK"),true);
  track.replayGain.albumGain=ParseGain(MusicTag(properties,"REPLAYGAIN_ALBUM_GAIN"),false);
  track.replayGain.albumPeak=ParseGain(MusicTag(properties,"REPLAYGAIN_ALBUM_PEAK"),true);
  if(opus) {
    // R128 tags must be unique and must not be combined with conventional
    // ReplayGain peaks, which may use a different reference or decoder.
    auto r128=[&](const char *key) {
      const auto values=properties.value(key);
      return values.size()==1?ParseR128Gain(values.front().to8Bit(true)):GainValue();
    };
    const GainValue tg=r128("R128_TRACK_GAIN"), ag=r128("R128_ALBUM_GAIN");
    if(tg.valid || ag.valid) {
      track.replayGain=ReplayGain();
      track.replayGain.trackGain=tg;
      track.replayGain.albumGain=ag;
    }
  }
}

inline bool ReadMusicTags(const std::string &path, Track &track)
{
  TagLib::FileRef ref(path.c_str(),false);
  if(ref.isNull() || !ref.file() || !ref.file()->isValid()) return false;
  ApplyMusicTags(ref.file()->properties(),track,dynamic_cast<TagLib::Ogg::Opus::File*>(ref.file())!=nullptr);
  return true;
}
} // namespace mp3library
#endif
