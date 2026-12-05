// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "service.h"
#include "music-query.h"
#include "music-replay-artwork.h"
#include <map>

namespace mp3library {
// Same two existing workers and single outstanding request. Direct reads
// are advanced by their non-UI caller, legacy reads by MainThreadHook.
// Configured non-mounting source roots are copied on the VDR owner at
// startup. No VDR object is borrowed by the direct caller.
class ServiceArtwork {
  QueryWorker query;
  ReplayArtworkWorker artwork;
  std::mutex owner;
  std::map<std::string,std::string> roots;
  uint64_t active=0,render=0;
  int64_t track=0;
  bool direct=false,done=false,stopped=false;
  unsigned status=MP3_CATALOG_FAILED;
  std::vector<unsigned char> png;
  void Reset() {
    active=render=0;track=0;direct=done=false;png.clear();
  }
  void Advance() {
    if(!active||done)return;
    if(!render && query.HasCompletion()) {
      QueryResult result;
      if(query.Take(active,result)) {
        if(result.ok && result.tracks.size()==1 && result.tracks.front().id==track) {
          const auto &row=result.tracks.front();
          const auto root=roots.find(row.source);
          std::string dir,name;
          if(root!=roots.end() && SplitTrackPath(row.path,dir,name))
            render=artwork.SubmitCatalogPreview(root->second,row.path,row.source);
        }
        if(!render){status=MP3_CATALOG_FAILED;done=true;}
      }
    }
    if(render && artwork.HasCompletion()) {
      ReplayArtworkResult result;
      if(artwork.Take(render,result)) {
        png=std::move(result.png);status=MP3_CATALOG_ACCEPTED;done=true;
      }
    }
  }
public:
  void ConfigurePreparedCache(const std::string &root) {
    std::lock_guard<std::mutex> guard(owner);artwork.ConfigurePreparedCache(root);
  }
  void SetSources(std::map<std::string,std::string> sources) {
    std::lock_guard<std::mutex> guard(owner);roots=std::move(sources);
  }
#ifdef HAVE_MUSIC_ONLINE_COVERS
  void ConfigureOnlineCache(const std::string &path) {
    std::lock_guard<std::mutex> guard(owner);artwork.ConfigureOnlineCache(path);
    // A ready result may be derived from an invalidated online source.
    if(done && active){png.clear();status=MP3_CATALOG_FAILED;}
  }
#endif
#ifdef HAVE_MUSIC_ONLINE_METADATA
  void ConfigureAssignments(const std::string &db,const std::string &path) {
    std::lock_guard<std::mutex> guard(owner);artwork.ConfigureAssignments(db,path);
    if(done && active){png.clear();status=MP3_CATALOG_FAILED;}
  }
#endif
  void Submit(const std::string &db,MP3CatalogArtworkV1 &in,bool isDirect=false) {
    in.requestId=0;in.status=MP3_CATALOG_INVALID;
    if(in.trackId<=0)return;
    std::unique_lock<std::mutex> guard(owner,std::try_to_lock);
    if(!guard.owns_lock()){in.status=MP3_CATALOG_BUSY;return;}
    if(stopped||db.empty()){in.status=MP3_CATALOG_DISABLED;return;}
    if(active){in.status=MP3_CATALOG_BUSY;return;}
    Query q;q.kind=Query::Kind::ArtworkTrack;q.trackId=in.trackId;q.limit=1;
    active=query.Submit(db,q);
    if(!active){in.status=MP3_CATALOG_FAILED;return;}
    track=in.trackId;direct=isDirect;in.requestId=active;in.status=MP3_CATALOG_ACCEPTED;
  }
  bool TakeLegacy(MP3CatalogArtworkResultV1 &out,std::vector<unsigned char> &bytes) {
    std::unique_lock<std::mutex> guard(owner,std::try_to_lock);
    if(!guard.owns_lock()||!active||direct)return false;
    Advance();if(!done)return false;
    bytes=std::move(png);out={};out.size=sizeof(out);out.status=status;
    out.trackId=track;out.requestId=active;out.bytes=static_cast<uint32_t>(bytes.size());
    out.png=bytes.empty()?nullptr:bytes.data();Reset();return true;
  }
  void TakeDirect(MP3CatalogArtworkReadTakeV1 &out) {
    out.ready=0;out.bytes=0;
    if(!out.png||out.capacity<MaxArtworkBytes){out.ready=2;return;}
    std::unique_lock<std::mutex> guard(owner,std::try_to_lock);
    if(!guard.owns_lock())return;
    if(!direct||!active||out.requestId!=active||out.trackId!=track){out.ready=2;return;}
    Advance();if(!done)return;
    if(png.size()>out.capacity){out.ready=2;Reset();return;}
    if(!png.empty())std::copy(png.begin(),png.end(),out.png);
    out.bytes=static_cast<uint32_t>(png.size());out.status=status;out.ready=1;Reset();
  }
  void CancelDirect(uint64_t id) {
    std::lock_guard<std::mutex> guard(owner);
    if(!direct||!id||id!=active)return;
    query.Cancel(active);if(render)artwork.Cancel(render);Reset();
  }
  void Stop() {
    std::lock_guard<std::mutex> guard(owner);
    stopped=true;query.Stop();artwork.Stop();Reset();
  }
};
}
