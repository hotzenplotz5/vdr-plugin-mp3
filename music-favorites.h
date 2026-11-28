// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_FAVORITES_H
#define VDR_MP3_MUSIC_FAVORITES_H
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>
#include <utility>
#include "music-library.h"

namespace mp3library {
struct FavoriteResult {
  sqlite3_int64 id=0;
  bool favorite=false,ok=false,playlist=false;
  PlaylistEdit action=PlaylistEdit::Create;
  sqlite3_int64 playlistId=0;
  std::string error;
};

// Accepted writes are not cancelled by menu navigation or superseded by a
// new read query. One bounded write at a time, with explicit acknowledgement.
class FavoriteWorker {
  struct Request {
    std::string path;
    sqlite3_int64 id=0;
    bool favorite=false,playlist=false;
    PlaylistEdit action=PlaylistEdit::Create;
    sqlite3_int64 playlistId=0;
    std::string name;
  };
  std::mutex mutex;
  std::condition_variable changed;
  std::thread thread;
  bool stopping=false,busy=false;
  std::atomic<bool> ready{false};
  Request pending;
  FavoriteResult completed;
  void Run() {
    for(;;) {
      Request request;
      {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock,[this]{return stopping || (pending.id!=0 || pending.playlist);});
        if(!pending.id && !pending.playlist && stopping) return;
        request=std::move(pending); pending=Request();
      }
      FavoriteResult result;
      result.id=request.id; result.favorite=request.favorite;
      result.playlist=request.playlist; result.action=request.action; result.playlistId=request.playlistId;
      try {
        Catalog catalog;
        result.ok=catalog.OpenForEdit(request.path) && (request.playlist?
          catalog.EditPlaylist(request.action,request.playlistId,request.id,request.name):
          catalog.SetFavorite(request.id,request.favorite));
        if(!result.ok) result.error=catalog.Error();
      } catch(const std::exception &e) { result.error=e.what(); }
      catch(...) { result.error="unknown favorites edit exception"; }
      {
        std::lock_guard<std::mutex> lock(mutex);
        completed=std::move(result);
        ready.store(true);
      }
      changed.notify_all();
    }
  }
public:
  FavoriteWorker()=default;
  ~FavoriteWorker() { Stop(); }
  FavoriteWorker(const FavoriteWorker&)=delete;
  FavoriteWorker& operator=(const FavoriteWorker&)=delete;
  bool Submit(const std::string &path,sqlite3_int64 id,bool favorite) {
    std::lock_guard<std::mutex> lock(mutex);
    if(stopping || busy || path.empty() || id<=0) return false;
    if(!thread.joinable()) {
      try { thread=std::thread([this]{Run();}); }
      catch(...) { return false; }
    }
    pending.path=path; pending.id=id; pending.favorite=favorite;
    busy=true;
    changed.notify_all();
    return true;
  }
  bool SubmitPlaylist(const std::string &path,PlaylistEdit action,sqlite3_int64 playlistId,
                      sqlite3_int64 trackId,const std::string &name) {
    std::lock_guard<std::mutex> lock(mutex);
    if(stopping || busy || path.empty()) return false;
    if(!thread.joinable()) {
      try { thread=std::thread([this]{Run();}); } catch(...) { return false; }
    }
    pending.path=path; pending.playlist=true; pending.action=action;
    pending.playlistId=playlistId; pending.id=trackId; pending.name=name;
    busy=true; changed.notify_all(); return true;
  }
  bool HasCompletion() const { return ready.load(); }
  bool Take(FavoriteResult &result) {
    std::lock_guard<std::mutex> lock(mutex);
    if(!ready.load()) return false;
    result=std::move(completed); completed=FavoriteResult();
    ready.store(false); busy=false;
    return true;
  }
  bool Wait(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex);
    return changed.wait_for(lock,timeout,[this]{return ready.load();});
  }
  // Drain an accepted write on shutdown. No OSD object or callback is retained.
  void Stop() {
    {
      std::lock_guard<std::mutex> lock(mutex);
      stopping=true;
    }
    changed.notify_all();
    if(thread.joinable()) thread.join();
  }
};
}
#endif
