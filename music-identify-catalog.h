// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_IDENTIFY_CATALOG_H
#define VDR_MP3_MUSIC_IDENTIFY_CATALOG_H
#include "music-library.h"
#include "music-identify.h"
#include <sys/stat.h>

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
// Validate each indexed file against the scanner's exact stat fingerprint.
// Include source-relative path and fingerprint in the local-only signature;
// a rescan after a change cannot silently reactivate an older assignment.
inline bool ValidateAlbumFiles(const std::string &root,AlbumIdentificationInput &input,const OnlineCancel &cancel={}){
  input.album.localEvidence.clear();
  std::vector<const Track*> ordered;
  for(const auto &t:input.tracks)ordered.push_back(&t);
  std::sort(ordered.begin(),ordered.end(),[](const Track *a,const Track *b){return a->path<b->path;});
  std::string evidence="scan-v1:";
  for(const auto *t:ordered){
    if(OnlineCancelled(cancel)||t->fingerprint.empty())return false;
    std::string dir,name;
    if(!SplitTrackPath(t->path,dir,name))return false;
    const auto path=ArtworkJoin(root,t->path);
    struct stat st;
    if(!ArtworkRegular(path)||lstat(path.c_str(),&st)!=0||!S_ISREG(st.st_mode))return false;
    const auto suffix="|"+std::to_string(st.st_dev)+":"+std::to_string(st.st_ino)+":"+
      std::to_string(st.st_size)+":"+std::to_string(st.st_mtim.tv_sec)+":"+
      std::to_string(st.st_mtim.tv_nsec)+":"+std::to_string(st.st_ctim.tv_sec)+":"+std::to_string(st.st_ctim.tv_nsec);
    if(t->fingerprint.size()<suffix.size()||
       t->fingerprint.compare(t->fingerprint.size()-suffix.size(),suffix.size(),suffix)!=0)return false;
    if(t->path.size()>4096||t->fingerprint.size()>4096)return false;
    evidence+=std::to_string(t->path.size())+":"+t->path+std::to_string(t->fingerprint.size())+":"+t->fingerprint;
    if(evidence.size()>MaxAlbumSignature)return false;
  }
  input.album.localEvidence=std::move(evidence);
  return !OnlineCancelled(cancel);
}
// Worker-only lookup. No MusicBrainz transport, no writes, no source aliases.
inline std::string SavedAlbumRelease(const std::string &catalogPath,const std::string &assignmentPath,
    const std::string &source,const std::string &root,const std::string &relative,const OnlineCancel &cancel={}){
  if(catalogPath.empty()||assignmentPath.empty()||source.empty()||OnlineCancelled(cancel))return "";
  char canonical[PATH_MAX+1];
  if(!realpath(source.c_str(),canonical)||root!=canonical)return "";
  EnrichmentStore store;
  if(!store.OpenReadOnly(assignmentPath))return "";
  AlbumIdentificationInput input;
  {
    Catalog catalog;
    auto check=[](void *context)->int{return OnlineCancelled(*static_cast<const OnlineCancel*>(context))?1:0;};
    auto *context=const_cast<OnlineCancel*>(&cancel);
    if(!catalog.OpenReadOnly(catalogPath,check,context))return "";
    catalog.SetProgressHandler(1000,check,context);
    sqlite3_int64 id=0;
    if(!catalog.TrackIdForPath(source,relative,id)||!LoadAlbumIdentification(catalog,id,input))return "";
    if(input.key.source!=source)return "";
  }
  if(!ValidateAlbumFiles(root,input,cancel))return "";
  AlbumAssignment assignment;
  const auto status=store.Get(input.key,AlbumEvidenceSignature(input.album),assignment);
  return status==AssignmentStatus::Found&&!OnlineCancelled(cancel)?assignment.releaseMbid:"";
}
}
#endif
