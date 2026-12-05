// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_QUERY_H
#define VDR_MP3_MUSIC_QUERY_H

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <mutex>
#include <thread>
#include <utility>
#include "music-library.h"

namespace mp3library {
// Shared Linux monotonic clock for opt-in native latency measurements.
inline std::int64_t QueryMonotonicNs() {
  struct timespec ts{};
  if(clock_gettime(CLOCK_MONOTONIC,&ts)!=0) return 0;
  return std::int64_t(ts.tv_sec)*1000000000+ts.tv_nsec;
}
struct Query {
  enum class Kind { Artists, Albums, Genres, Tracks, AlbumPlayback, Playlists, PlaylistPlayback, ArtworkTrack };
  Kind kind=Kind::Tracks;
  std::string source,artist,album,genre,search,albumArtist;
  bool exactAlbumArtist=false,favoritesOnly=false,albumArtworkIds=false,opaqueAlbumSource=false,randomAlbums=false;
  bool traceTiming=false;
  int limit=101,offset=0;
  sqlite3_int64 playlistId=0,trackId=0;
  std::vector<sqlite3_int64> trackIds;
};
struct QueryResult {
  std::uint64_t id=0;
  std::int64_t startedNs=0,finishedNs=0,publishedNs=0;
  bool ok=false,supportsFavorites=false,supportsPlaylists=false;
  std::string error;
  std::vector<Track> tracks;
  std::vector<Group> groups;
};

// A single background reader owned by the plugin, not by an OSD menu.
// New requests replace queued work and suppress obsolete completion events.
// No filesystem or database calls are performed by Submit, Cancel or Take.
class QueryWorker {
  struct Request {
    std::uint64_t id=0;
    std::string path;
    Query query;
  };
  std::mutex mutex;
  std::condition_variable changed;
  std::thread thread;
  std::uint64_t next=0;
  std::atomic<std::uint64_t> latest{0};
  bool stopping=false;
  std::atomic<bool> ready{false};
  Request pending;
  QueryResult completed;

  struct Cancellation {
    const std::atomic<std::uint64_t> &latest;
    std::uint64_t id;
    static int Check(void *context) {
      const auto &state=*static_cast<const Cancellation *>(context);
      return state.latest.load()!=state.id;
    }
  };
  QueryResult Read(const Request &request,Catalog &artworkCatalog,std::string &artworkPath,Cancellation &artworkCancel) {
    QueryResult result;
    result.id=request.id;
    Cancellation transientCancel{latest,request.id};
    Catalog transientCatalog;
    const bool artwork=request.query.kind==Query::Kind::ArtworkTrack;
    Catalog &catalog=artwork?artworkCatalog:transientCatalog;
    Cancellation &cancel=artwork?artworkCancel:transientCancel;
    cancel.id=request.id;
    if(Cancellation::Check(&cancel)) { result.error="query cancelled"; return result; }
    // Keep only the dedicated artwork path open. Ordinary browse/play
    // requests retain their original per-request connection lifecycle.
    if(!artwork) {artworkCatalog.Close();artworkPath.clear();}
    const bool reuse=artwork&&request.path==artworkPath&&catalog.ReusableReadOnly();
    if(!(reuse?catalog.RefreshReadOnlyIdentity():catalog.OpenReadOnly(request.path,Cancellation::Check,&cancel))) {
      result.error=catalog.Error();
      if(artwork){artworkCatalog.Close();artworkPath.clear();}
      return result;
    }
    if(artwork)artworkPath=request.path;
    result.supportsFavorites=catalog.SupportsFavorites();
    result.supportsPlaylists=catalog.SupportsPlaylists();
    catalog.SetProgressHandler(1000,Cancellation::Check,&cancel);
    if(Cancellation::Check(&cancel)) { result.error="query cancelled"; return result; }
    const Query &q=request.query;
    switch(q.kind) {
      case Query::Kind::ArtworkTrack:
        result.ok=catalog.ArtworkTrack(q.trackId,result.tracks);
        break;
      case Query::Kind::Tracks: {
        std::string source=q.source;
        if(q.opaqueAlbumSource) {
          if(!catalog.ResolveAlbumSourceAlias(q.source,source)) break;
          if(source.empty()) { result.ok=true; break; }
        }
        result.ok=catalog.List(source,q.artist,q.album,q.genre,q.search,q.limit,q.offset,
                               result.tracks,q.exactAlbumArtist?&q.albumArtist:nullptr,false,q.favoritesOnly,q.playlistId,q.trackId,q.trackIds);
        break;
      }
      case Query::Kind::AlbumPlayback: {
        std::string source=q.source;
        if(q.opaqueAlbumSource) {
          if(!catalog.ResolveAlbumSourceAlias(q.source,source)) break;
          if(source.empty()) { result.ok=true; break; }
        }
        result.ok=catalog.List(source,"",q.album,"","",4097,0,result.tracks,
                               q.exactAlbumArtist?&q.albumArtist:nullptr,true);
        if(result.ok && result.tracks.size()>4096) {
          result.ok=false; result.tracks.clear();
          result.error="Album exceeds the 4096-track playback limit";
        }
        break;
      }
      case Query::Kind::Playlists:
        result.ok=catalog.Groups(GroupKind::Playlist,"",q.limit,q.offset,result.groups);
        break;
      case Query::Kind::PlaylistPlayback:
        if(q.playlistId<=0) { result.error="invalid playlist ID"; break; }
        result.ok=catalog.List("","","","","",4097,0,result.tracks,nullptr,true,false,q.playlistId);
        if(result.ok && result.tracks.size()>4096) {
          result.ok=false; result.tracks.clear(); result.error="Playlist exceeds the 4096-track playback limit";
        }
        break;
      case Query::Kind::Artists:
        result.ok=catalog.Groups(GroupKind::Artist,q.source,q.limit,q.offset,result.groups,"",false,q.genre);
        break;
      case Query::Kind::Albums:
        result.ok=catalog.Groups(GroupKind::Album,q.source,q.limit,q.offset,result.groups,q.artist,q.albumArtworkIds,q.genre,q.randomAlbums);
        break;
      case Query::Kind::Genres:
        result.ok=catalog.Groups(GroupKind::Genre,q.source,q.limit,q.offset,result.groups);
        break;
    }
    if(!result.ok && result.error.empty()) result.error=catalog.Error();
    if(artwork&&!result.ok){artworkCatalog.Close();artworkPath.clear();}
    return result;
  }
  void Run() {
    // The cancellation context outlives the retained SQLite connection.
    Cancellation artworkCancel{latest,0};
    Catalog artworkCatalog;
    std::string artworkPath;
    for(;;) {
      Request request;
      {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock,[this]{return stopping || pending.id!=0;});
        if(stopping) return;
        request=std::move(pending);
        pending=Request();
      }
      const auto started=request.query.traceTiming?QueryMonotonicNs():0;
      QueryResult result;
      result.id=request.id;
      try { result=Read(request,artworkCatalog,artworkPath,artworkCancel); }
      catch(const std::exception &e) { artworkCatalog.Close();artworkPath.clear();result.error=e.what(); }
      catch(...) { artworkCatalog.Close();artworkPath.clear();result.error="unknown catalog query exception"; }
      if(request.query.traceTiming) {
        result.startedNs=started;
        result.finishedNs=QueryMonotonicNs();
      }
      {
        std::lock_guard<std::mutex> lock(mutex);
        if(!stopping && latest==request.id) {
          if(request.query.traceTiming) result.publishedNs=QueryMonotonicNs();
          completed=std::move(result);
          ready.store(true);
        }
      }
      changed.notify_all();
    }
  }
public:
  QueryWorker()=default;
  ~QueryWorker() { Stop(); }
  QueryWorker(const QueryWorker&)=delete;
  QueryWorker& operator=(const QueryWorker&)=delete;
  // Called only by the owner thread. The worker starts lazily.
  std::uint64_t Submit(const std::string &path,const Query &query) {
    std::lock_guard<std::mutex> lock(mutex);
    if(stopping || path.empty()) return 0;
    if(!thread.joinable()) {
      try { thread=std::thread([this]{Run();}); }
      catch(...) { return 0; }
    }
    Request request;
    if(++next==0) ++next;
    request.id=next;
    request.path=path;
    request.query=query;
    latest=request.id;
    pending=std::move(request);
    completed=QueryResult();
    ready.store(false);
    changed.notify_all();
    return latest.load();
  }
  void Cancel(std::uint64_t id) {
    std::lock_guard<std::mutex> lock(mutex);
    if(id && latest==id) {
      latest=0;
      pending=Request();
      completed=QueryResult();
      ready.store(false);
      changed.notify_all();
    }
  }
  // Fast event flag for the native main-thread dispatcher. No query polling.
  bool HasCompletion() const { return ready.load(); }
  bool Take(std::uint64_t id,QueryResult &result) {
    std::lock_guard<std::mutex> lock(mutex);
    if(!id || completed.id!=id) return false;
    result=std::move(completed);
    completed=QueryResult();
    ready.store(false);
    return true;
  }
  // For standalone tests or non-UI callers. Never wait in the OSD.
  bool Wait(std::uint64_t id,std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex);
    changed.wait_for(lock,timeout,[this,id]{return stopping || latest!=id || completed.id==id;});
    return id && completed.id==id;
  }
  // Shutdown only, never called by a menu destructor. Superseded and
  // cancelled SQL VM work stops at its progress callback. A local busy
  // timeout is not a deadline for an uninterruptible filesystem syscall.
  void Stop() {
    {
      std::lock_guard<std::mutex> lock(mutex);
      stopping=true;
      latest=0;
      pending=Request();
      completed=QueryResult();
      ready.store(false);
    }
    changed.notify_all();
    if(thread.joinable()) thread.join();
  }
};
} // namespace mp3library
#endif
