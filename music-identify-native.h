// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_IDENTIFY_NATIVE_H
#define VDR_MP3_MUSIC_IDENTIFY_NATIVE_H
#include "music-identify-catalog.h"
#include "music-tags.h"
#include "music-worker.h"
#include <cerrno>

namespace mp3library {
inline Worker::Snapshot NativeIdentifyAlbum(const std::string &catalogPath,const std::string &assignmentPath,
    const std::vector<std::string> &sources,sqlite3_int64 id,const std::atomic<bool> &cancel,
    IdentificationResult *published=nullptr,bool review=false,
    const std::string &selection="",const IdentificationResult *previous=nullptr,bool refresh=false,bool remove=false){
  using State=Worker::State;
  Worker::Snapshot result;
  auto finish=[&](State state,const std::string &detail){result.state=state;result.detail=detail;return result;};
  auto cancelled=[&]{return cancel.load();};
  AlbumIdentificationInput input;
  {
    Catalog catalog;
    auto check=[](void *context)->int{return static_cast<const std::atomic<bool>*>(context)->load()?1:0;};
    auto *context=const_cast<std::atomic<bool>*>(&cancel);
    if(!catalog.OpenReadOnly(catalogPath,check,context))
      return finish(cancelled()?State::Cancelled:State::Failed,"catalog unavailable");
    catalog.SetProgressHandler(1000,check,context);
    if(!LoadAlbumIdentification(catalog,id,input))
      return finish(cancelled()?State::Cancelled:State::Failed,"album unavailable, incomplete or exceeds 256 tracks");
  }
  if(std::find(sources.begin(),sources.end(),input.key.source)==sources.end())
    return finish(State::Failed,"source not configured");
  char canonical[PATH_MAX+1];
  if(cancelled())return finish(State::Cancelled,"cancelled");
  if(!realpath(input.key.source.c_str(),canonical))return finish(State::Failed,"source unavailable");
  const std::string root=canonical;
  if(!ValidateAlbumFiles(root,input,cancelled))
    return finish(cancelled()?State::Cancelled:State::Failed,"album files changed; rescan required");
  // Inspect every track's explicit release ID before any online search.
  // A missing/unreadable source or conflicting tags never trigger guessing.
  for(const auto &track:input.tracks){
    if(cancelled())return finish(State::Cancelled,"cancelled");
    std::string dir,name;
    if(!SplitTrackPath(track.path,dir,name))return finish(State::Failed,"invalid track path");
    const auto path=ArtworkJoin(root,track.path);
    if(!ArtworkRegular(path))return finish(State::Failed,"track unavailable");
    TagLib::FileRef ref(path.c_str(),false);
    if(ref.isNull()||!ref.file()||!ref.file()->isValid())
      return finish(State::Failed,"track tags unavailable");
    const auto properties=ref.file()->properties();
    const auto values=properties.value("MUSICBRAINZ_ALBUMID");
    if(values.size()==0)continue;
    const auto mbid=MusicReleaseMbid(properties);
    if(mbid.empty()||(!input.album.releaseMbid.empty()&&mbid!=input.album.releaseMbid))
      return finish(State::Complete,"ambiguous release tags");
    input.album.releaseMbid=mbid;
  }
  if(cancelled())return finish(State::Cancelled,"cancelled");
  if(!input.album.releaseMbid.empty()&&!refresh){
    if(!selection.empty()||remove)return finish(State::Failed,"embedded release ID takes precedence");
    if(published){
      published->status=IdentificationStatus::Tagged;
      published->assignment.releaseMbid=input.album.releaseMbid;
      EnrichmentStore existing;
      if(existing.OpenReadOnly(assignmentPath))existing.GetReleaseMetadata(input.album.releaseMbid,published->metadata);
    }
    return finish(State::Complete,"tagged "+input.album.releaseMbid);
  }
  if(!ValidateAlbumFiles(root,input,cancelled))
    return finish(cancelled()?State::Cancelled:State::Failed,"album files changed; rescan required");
  EnrichmentStore store;
  if(remove){
    if(!previous||review||refresh||!selection.empty()||!input.album.releaseMbid.empty()||
       previous->key.source!=input.key.source||previous->key.artist!=input.key.artist||
       previous->key.album!=input.key.album||previous->evidence.empty()||
       previous->evidence!=AlbumEvidenceSignature(input.album))
      return finish(State::Failed,"album assignment changed; identify again");
    if(cancelled())return finish(State::Cancelled,"cancelled");
    // A removal is never a reason to create or migrate a missing database.
    // Open an existing database only after confirming that the observed row exists.
    AlbumAssignment observed;
    {
      EnrichmentStore reader;
      if(!reader.OpenReadOnly(assignmentPath))return finish(State::Failed,"enrichment database unavailable");
      const auto status=reader.Get(input.key,previous->evidence,observed);
      if(status!=AssignmentStatus::Found&&status!=AssignmentStatus::Stale)
        return finish(State::Failed,"album assignment changed; identify again");
    }
    if(cancelled())return finish(State::Cancelled,"cancelled");
    if(!store.Open(assignmentPath))return finish(State::Failed,"enrichment database unavailable");
    if(cancelled())return finish(State::Cancelled,"cancelled");
    if(!store.RemoveObserved(input.key,previous->assignment))
      return finish(State::Failed,"album assignment changed; identify again");
    return finish(State::Complete,"assignment removed");
  }
  if(!store.Open(assignmentPath))return finish(State::Failed,"enrichment database unavailable");
  if(!selection.empty()&&!previous)return finish(State::Failed,"missing candidate evidence");
  if(refresh&&(!selection.empty()||review))return finish(State::Failed,"invalid refresh request");
  // Revalidate the same indexed file fingerprints after provider I/O and
  // before persisting a match or a refresh. This is worker-only I/O.
  const auto validate=[&]{return ValidateAlbumFiles(root,input,cancelled);};
  const auto identified=refresh?
    RefreshAlbumMetadata(true,store,input.key,input.album,std::time(nullptr),
      [](const std::string &release,BrainzRelease &out,const OnlineCancel &stop){return BrainzHttps::Lookup(true,release,out,stop);},cancelled,validate):
    selection.empty()?IdentifyAlbumOnline(true,store,input.key,input.album,std::time(nullptr),cancelled,review,validate):
    ConfirmAlbumCandidate(store,input.key,input.album,*previous,selection,std::time(nullptr),cancelled);
  if(published)*published=identified;
  switch(identified.status){
    case IdentificationStatus::Cancelled:return finish(State::Cancelled,"cancelled");
    case IdentificationStatus::Tagged:return finish(State::Complete,(refresh?"refreshed tagged ":"tagged ")+identified.assignment.releaseMbid);
    case IdentificationStatus::Cached:return finish(State::Complete,(refresh?"refreshed ":"cached ")+identified.assignment.releaseMbid);
    case IdentificationStatus::Matched:return finish(State::Complete,"matched "+identified.assignment.releaseMbid);
    case IdentificationStatus::Manual:return finish(State::Complete,"manual "+identified.assignment.releaseMbid);
    case IdentificationStatus::Probable:return finish(State::Complete,"probable; manual selection required");
    case IdentificationStatus::Ambiguous:return finish(State::Complete,"ambiguous; manual selection required");
    case IdentificationStatus::NoMatch:return finish(State::Complete,"no match");
    case IdentificationStatus::StaleManual:return finish(State::Complete,"manual assignment stale; correction required");
    case IdentificationStatus::Retry:return finish(State::Failed,"provider unavailable or rate limited; retry manually");
    case IdentificationStatus::Disabled:return finish(State::Failed,"disabled");
    case IdentificationStatus::Error:return finish(State::Failed,"identification or persistence failed");
  }
  return finish(State::Failed,"unknown result");
}
// Owner thread starts/cancels jobs. The OSD receives immutable in-memory
// snapshots only, not a database handle or a provider transport.
struct NativeIdentificationView {
  sqlite3_int64 trackId=0;
  std::uint64_t revision=0;
  Worker::Snapshot state;
  IdentificationResult result;
};
class NativeIdentificationWorker {
  mutable std::mutex mutex;
  sqlite3_int64 trackId=0;
  IdentificationResult result;
  Worker::Snapshot published;
  bool invalidated=false;
  std::atomic<std::uint64_t> revision{0};
  std::atomic<bool> running{false};
  Worker worker;
public:
  ~NativeIdentificationWorker(){Stop();}
  bool Start(const std::string &catalog,const std::string &assignments,
      const std::vector<std::string> &sources,sqlite3_int64 id,bool review=false,
      const std::string &selection="",std::uint64_t expectedRevision=0,bool refresh=false,bool remove=false){
    if(id<=0||running.load())return false;
    IdentificationResult previous;
    {
      std::lock_guard<std::mutex> lock(mutex);
      if(!selection.empty()||remove){
        if(trackId!=id||revision.load()!=expectedRevision||
           published.state!=Worker::State::Complete||invalidated)return false;
        if(remove){
          if(result.evidence.empty()||result.assignment.releaseMbid.empty()||
             (result.status!=IdentificationStatus::Cached&&result.status!=IdentificationStatus::Matched&&
              result.status!=IdentificationStatus::Manual&&result.status!=IdentificationStatus::StaleManual))return false;
        }else if(std::none_of(result.match.candidates.begin(),result.match.candidates.end(),
             [&](const AlbumMatchCandidate &c){return c.releaseMbid==selection;}))return false;
        previous=result;
      }
      trackId=id;result=IdentificationResult();invalidated=false;
    }
    return worker.Start([this,catalog,assignments,sources,id,review,selection,previous,refresh,remove](const std::atomic<bool> &cancel){
      IdentificationResult value;
      auto state=NativeIdentifyAlbum(catalog,assignments,sources,id,cancel,&value,review,selection,&previous,refresh,remove);
      {
        std::lock_guard<std::mutex> lock(mutex);
        if(!invalidated)result=std::move(value);
      }
      return state;
    },[this](const Worker::Snapshot &state){
      std::lock_guard<std::mutex> lock(mutex);
      published=state;
      if(invalidated){
        result=IdentificationResult();
        if(state.state!=Worker::State::Running){
          published.state=Worker::State::Cancelled;
          published.detail="cancelled";
        }
      }
      revision.fetch_add(1);
      running.store(state.state==Worker::State::Running);
    });
  }
  bool Running() const{return running.load();}
  std::uint64_t Revision() const{return revision.load();}
  Worker::Snapshot Status() const{
    std::lock_guard<std::mutex> lock(mutex);return published;
  }
  NativeIdentificationView View() const{
    NativeIdentificationView view;
    std::lock_guard<std::mutex> lock(mutex);
    view.state=published;view.trackId=trackId;view.revision=revision.load();
    if(view.state.state==Worker::State::Complete&&!invalidated)view.result=result;
    return view;
  }
  void Cancel(){worker.Cancel();}
  // Runtime opt-out invalidates even completed candidate snapshots. An
  // outstanding worker still owns its slot until it actually terminates.
  void Invalidate(){
    worker.Cancel();
    std::lock_guard<std::mutex> lock(mutex);
    invalidated=true;trackId=0;result=IdentificationResult();
    if(!running.load())published=Worker::Snapshot();
    revision.fetch_add(1);
  }
  void Stop(){worker.Stop();}
};
}
#endif
