// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_LYRICS_WORKER_H
#define VDR_MP3_MUSIC_LYRICS_WORKER_H
#include "music-lyrics.h"
#include "music-path.h"
#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <chrono>
#include <cstdlib>
#include <fcntl.h>
#include <functional>
#include <limits.h>
#include <memory>
#include <mutex>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#ifdef HAVE_MUSIC_TAGLIB
#include <fileref.h>
#include <tfile.h>
#include <tpropertymap.h>
#endif

namespace mp3lyrics {
using Cancelled=std::function<bool()>;
enum class Origin { None, Lrc, Embedded, Txt };
struct Result {
  Lyrics lyrics;
  Origin origin=Origin::None;
};
inline std::string Join(const std::string &root,const std::string &relative) {
  return root+(root=="/"?"":"/")+relative;
}
// Worker-only consistency check, same canonical-path policy as artwork.
// Not a filesystem sandbox; remote filesystem syscalls may block.
inline bool Regular(const std::string &path) {
  char actual[PATH_MAX+1];
  struct stat st;
  return realpath(path.c_str(),actual) && path==actual &&
    lstat(path.c_str(),&st)==0 && S_ISREG(st.st_mode);
}
class File {
  int fd;
public:
  explicit File(int value):fd(value){}
  ~File(){if(fd>=0)close(fd);}
  File(const File&)=delete;
  File& operator=(const File&)=delete;
  int Get() const {return fd;}
};
inline Lyrics ReadText(const std::string &path,bool lrc,const Cancelled &cancelled) {
  if(cancelled() || !Regular(path)) return {};
  File file(open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK));
  if(file.Get()<0) return {};
  struct stat st;
  if(fstat(file.Get(),&st)!=0 || !S_ISREG(st.st_mode)) return {};
  if(st.st_size<0 || static_cast<unsigned long long>(st.st_size)>MaxBytes) return Invalid();
  std::string data;
  char buffer[8192];
  while(!cancelled()) {
    const auto n=read(file.Get(),buffer,sizeof(buffer));
    if(n==0) return Parse(data,lrc);
    if(n<0) {if(errno==EINTR)continue;return Invalid();}
    if(static_cast<std::size_t>(n)>MaxBytes-data.size()) return Invalid();
    data.append(buffer,static_cast<std::size_t>(n));
  }
  return {};
}
inline bool Available(const Lyrics &l) {return l.kind==Kind::Timed || l.kind==Kind::Plain || l.kind==Kind::Instrumental;}
inline Result ResolveLocal(const std::string &root,const std::string &relative,bool preferTimed,const Cancelled &cancelled) {
  Result result;
  std::string dir,name;
  if(cancelled() || root.empty() || root.front()!='/' ||
     !mp3library::SplitTrackPath(relative,dir,name)) return result;
  const auto path=Join(root,relative);
  if(!Regular(path) || cancelled()) return result;
  const auto dot=name.find_last_of('.');
  const auto stem=dot==std::string::npos || dot==0?name:name.substr(0,dot);
  const auto base=Join(dir.empty()?root:Join(root,dir),stem);
  // Keep the first viable plain fallback while looking for timed text.
  auto consider=[&](Lyrics value,Origin origin) {
    if(!Available(value)) {
      if(value.kind==Kind::Invalid && result.lyrics.kind==Kind::Missing) result.lyrics.kind=Kind::Invalid;
      return false;
    }
    if(!Available(result.lyrics) ||
       (preferTimed && value.kind==Kind::Timed && result.lyrics.kind!=Kind::Timed)) {
      result.lyrics=std::move(value);result.origin=origin;
    }
    return !preferTimed || result.lyrics.kind==Kind::Timed || result.lyrics.kind==Kind::Instrumental;
  };
  if(consider(ReadText(base+".lrc",true,cancelled),Origin::Lrc) || cancelled()) return cancelled()?Result():result;
#ifdef HAVE_MUSIC_TAGLIB
  // TagLib's generic properties expose plain lyrics and some textual
  // synchronized variants. Binary ID3 SYLT requires a separate adapter.
  TagLib::FileRef ref(path.c_str(),false);
  if(!cancelled() && !ref.isNull() && ref.file() && ref.file()->isValid()) {
    const auto tags=ref.file()->properties();
    for(const char *key:{"SYNCEDLYRICS","LYRICS","UNSYNCEDLYRICS"}) {
      const auto values=tags.value(key);
      // Do not choose arbitrarily between different embedded translations.
      if(values.size()!=1) continue;
      const auto text=values.front().to8Bit(true);
      if(consider(Parse(text,true),Origin::Embedded) || cancelled()) return cancelled()?Result():result;
    }
  }
#endif
  if(!cancelled()) consider(ReadText(base+".txt",false,cancelled),Origin::Txt);
  return cancelled()?Result():result;
}

// Latest track/view request wins. The worker never calls back into VDR;
// callers take immutable shared snapshots from memory only.
class Worker {
public:
  using Resolver=std::function<Result(const std::string&,const std::string&,bool,const Cancelled&)>;
  struct Snapshot {
    std::uint64_t id=0;
    bool pending=false;
    std::shared_ptr<const Result> result;
  };
private:
  struct Request {
    std::uint64_t id=0;
    std::string root,relative;
    bool preferTimed=true;
  };
  mutable std::mutex mutex;
  std::condition_variable changed;
  std::thread thread;
  Resolver resolver;
  std::atomic<std::uint64_t> latest{0};
  std::uint64_t next=0;
  bool stopping=false;
  Request pending;
  Snapshot snapshot;
  void Run() {
    for(;;) {
      Request request;
      {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock,[&]{return stopping || pending.id!=0;});
        if(stopping) return;
        request=std::move(pending);pending=Request();
      }
      auto cancelled=[&]{return latest.load()!=request.id;};
      std::shared_ptr<const Result> value;
      try {
        value=std::make_shared<const Result>(resolver(request.root,request.relative,request.preferTimed,cancelled));
      } catch(...) {}
      {
        std::lock_guard<std::mutex> lock(mutex);
        if(!stopping && !cancelled()) {snapshot.pending=false;snapshot.result=std::move(value);}
      }
      changed.notify_all();
    }
  }
public:
  explicit Worker(Resolver resolve=ResolveLocal):resolver(std::move(resolve)){}
  Worker(const Worker&)=delete;
  Worker& operator=(const Worker&)=delete;
  ~Worker(){Stop();}
  std::uint64_t Submit(const std::string &root,const std::string &relative,bool preferTimed=true) {
    std::lock_guard<std::mutex> lock(mutex);
    if(stopping) return 0;
    if(!thread.joinable()) {
      try {thread=std::thread([this]{Run();});} catch(...) {return 0;}
    }
    if(++next==0)++next;
    pending.id=next;pending.root=root;pending.relative=relative;pending.preferTimed=preferTimed;
    latest.store(next);snapshot.id=next;snapshot.pending=true;snapshot.result.reset();
    changed.notify_all();
    return next;
  }
  void Cancel() {
    std::lock_guard<std::mutex> lock(mutex);
    latest.store(0);pending=Request();snapshot=Snapshot();changed.notify_all();
  }
  Snapshot Get() const {std::lock_guard<std::mutex> lock(mutex);return snapshot;}
  bool Wait(std::uint64_t id,std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex);
    changed.wait_for(lock,timeout,[&]{return stopping || snapshot.id!=id || !snapshot.pending;});
    return id && snapshot.id==id && !snapshot.pending;
  }
  void Stop() {
    {
      std::lock_guard<std::mutex> lock(mutex);
      stopping=true;latest.store(0);pending=Request();snapshot=Snapshot();changed.notify_all();
    }
    if(thread.joinable())thread.join();
  }
};

// Playback publishes a copied track identity; only a visible lyrics view
// submits work. Closing it clears results without waiting for filesystem I/O.
class Session {
  mutable std::mutex mutex;
  Worker worker;
  std::string root,relative;
  bool visible=false,preferTimed=true;
  void Submit() {
    if(visible && !root.empty() && !relative.empty()) worker.Submit(root,relative,preferTimed);
  }
public:
  explicit Session(Worker::Resolver resolver=ResolveLocal):worker(std::move(resolver)){}
  void Track(const std::string &base,const std::string &path) {
    std::lock_guard<std::mutex> lock(mutex);
    worker.Cancel();root=base;relative=path;Submit();
  }
  void View(bool show,bool prefer=true) {
    std::lock_guard<std::mutex> lock(mutex);
    if(visible==show && preferTimed==prefer)return;
    worker.Cancel();visible=show;preferTimed=prefer;Submit();
  }
  Worker::Snapshot Get() const {return worker.Get();}
  void Stop() {worker.Stop();}
};
}
#endif
