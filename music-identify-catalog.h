// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_IDENTIFY_CATALOG_H
#define VDR_MP3_MUSIC_IDENTIFY_CATALOG_H
#include "music-library.h"
#include "music-identify.h"

namespace mp3library {
constexpr int MaxIdentificationTracks=256;
struct AlbumIdentificationInput {
  EnrichmentKey key;
  AlbumMatchData album;
  std::vector<Track> tracks;
};
inline std::string EffectiveAlbumArtist(const Track &t) {
  return t.albumArtist.empty()?t.artist:t.albumArtist;
}
// Worker-only read, bounded exact album identity. No path access or network.
inline bool LoadAlbumIdentification(Catalog &catalog,sqlite3_int64 id,AlbumIdentificationInput &out){
  out=AlbumIdentificationInput();
  if(id<=0)return false;
  std::vector<Track> selected;
  if(!catalog.List("","","","","",1,0,selected,nullptr,false,false,0,id)||selected.size()!=1)return false;
  const auto &first=selected.front();
  AlbumIdentificationInput input;
  input.key.source=first.source;input.key.album=first.album;input.key.artist=EffectiveAlbumArtist(first);
  if(input.key.source.empty()||input.key.album.empty()||input.key.artist.empty())return false;
  if(!catalog.List(input.key.source,"",input.key.album,"","",MaxIdentificationTracks+1,0,input.tracks,&input.key.artist,true)||
     input.tracks.empty()||input.tracks.size()>MaxIdentificationTracks)return false;
  auto &album=input.album;
  album.title=input.key.album;album.albumArtist=input.key.artist;
  album.trackCount=static_cast<int>(input.tracks.size());
  bool selectedPresent=false,unknownDisc=false,conflictingYear=false;
  for(const auto &t:input.tracks){
    if(t.id==id)selectedPresent=true;
    AlbumMatchTrack track;
    track.disc=t.disc;track.number=t.number;track.title=t.title;track.artist=t.artist;track.durationMs=t.durationMs;
    album.tracks.push_back(std::move(track));
    if(t.disc<=0)unknownDisc=true;else album.discCount=std::max(album.discCount,t.disc);
    if(t.year>0){
      if(album.year>0&&album.year!=t.year)conflictingYear=true;
      else album.year=t.year;
    }
  }
  if(!selectedPresent)return false;
  // Missing disc numbers or contradictory years cannot establish an exact edition.
  if(unknownDisc||conflictingYear)album.discCount=0;
  if(conflictingYear)album.year=0;
  out=std::move(input);
  return true;
}
}
#endif
