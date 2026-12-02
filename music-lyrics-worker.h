// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_LYRICS_WORKER_H
#define VDR_MP3_MUSIC_LYRICS_WORKER_H
#include "music-lyrics.h"
#include "music-path.h"
#ifdef HAVE_MUSIC_ONLINE_METADATA
#include "music-lyrics-online.h"
#endif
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
#include <mpegfile.h>
#include <id3v2tag.h>
#include <synchronizedlyricsframe.h>
#include <unsynchronizedlyricsframe.h>
#endif

namespace mp3lyrics {
using Cancelled=std::function<bool()>;
enum class Origin { None, Lrc, Embedded, Txt, Online };
enum class OnlineOutcome { None, Missing, Unavailable, Mismatch };
struct Result {
  Lyrics lyrics;
  Origin origin=Origin::None;
  OnlineOutcome online=OnlineOutcome::None;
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
#ifdef HAVE_MUSIC_TAGLIB
// Read-only ID3 adapter. Never interpret MPEG-frame counts as milliseconds;
// VBR/frame timing would require a separately verified conversion.
inline Lyrics ReadSylt(TagLib::ID3v2::Tag *tag,const Cancelled &cancelled) {
  if(!tag || cancelled())return {};
  using Frame=TagLib::ID3v2::SynchronizedLyricsFrame;
  const auto frames=tag->frameList("SYLT");
  const Frame *candidate=nullptr;
  for(auto *raw:frames) {
    const auto *frame=dynamic_cast<const Frame*>(raw);
    if(!frame || frame->type()!=Frame::Lyrics)continue;
    if(candidate)return Invalid(); // ambiguous language/description
    candidate=frame;
  }
  if(!candidate)return {};
  if(candidate->timestampFormat()!=Frame::AbsoluteMilliseconds)return Invalid();
  const auto entries=candidate->synchedText();
  if(entries.size()>MaxLines)return Invalid();
  Lyrics out;
  std::size_t bytes=0;
  bool textPresent=false;
  for(const auto &entry:entries) {
    if(cancelled())return {};
    auto text=entry.text.to8Bit(true);
    if(entry.time>static_cast<unsigned>(MaxTimeMs) || text.size()>MaxLineBytes ||
       text.size()>MaxBytes-bytes || !Utf8(text))return Invalid();
    bytes+=text.size();
    // SYLT fragments may contain a line break marking the next lyric line.
    // Preserve fragment timing without inventing timestamps for split lines.
    for(char &ch:text)if(ch=='\r'||ch=='\n')ch=' ';
    textPresent=textPresent||HasText(text);
    out.lines.push_back({static_cast<int>(entry.time),std::move(text)});
  }
  if(!textPresent)return {};
  std::stable_sort(out.lines.begin(),out.lines.end(),[](const Line &a,const Line &b){return a.ms<b.ms;});
  out.kind=Kind::Timed;return out;
}
inline Lyrics ReadUslt(TagLib::ID3v2::Tag *tag,const Cancelled &cancelled) {
  if(!tag || cancelled())return {};
  const auto frames=tag->frameList("USLT");
  if(frames.size()!=1)return frames.isEmpty()?Lyrics():Invalid();
  const auto *frame=dynamic_cast<const TagLib::ID3v2::UnsynchronizedLyricsFrame*>(frames.front());
  return frame?Parse(frame->text().to8Bit(true),true):Invalid();
}
#endif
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
  // Native ID3 frames first; generic textual properties cover other formats.
  TagLib::FileRef ref(path.c_str(),false);
  if(!cancelled() && !ref.isNull() && ref.file() && ref.file()->isValid()) {
    auto *mpeg=dynamic_cast<TagLib::MPEG::File*>(ref.file());
    auto *id3=mpeg?mpeg->ID3v2Tag(false):nullptr;
    if(consider(ReadSylt(id3,cancelled),Origin::Embedded) || cancelled())return cancelled()?Result():result;
    if(consider(ReadUslt(id3,cancelled),Origin::Embedded) || cancelled())return cancelled()?Result():result;
    const auto tags=ref.file()->properties();
    for(const char *key:{"SYNCEDLYRICS","LYRICS","UNSYNCEDLYRICS"}) {
      // An ambiguous MPEG USLT must not become an arbitrary generic tag.
      if(id3 && id3->frameList("USLT").size()>1 && std::string(key)!="SYNCEDLYRICS")continue;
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
#ifdef HAVE_MUSIC_ONLINE_METADATA
    Signature signature;
    bool online=false;
#endif
  };
  mutable std::mutex mutex;
  std::condition_variable changed;
  std::thread thread;
  Resolver resolver;
  std::function<void()> completionHint;
#ifdef HAVE_MUSIC_ONLINE_METADATA
  LyricsFetch fetch;
  bool resetCache=false;
#endif
  std::atomic<std::uint64_t> latest{0};
  std::uint64_t next=0;
  bool stopping=false;
  Request pending;
  Snapshot snapshot;
  void Run() {
#ifdef HAVE_MUSIC_ONLINE_METADATA
    LyricsCache cache;
#endif
    for(;;) {
      Request request;
      {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock,[&]{return stopping || pending.id!=0
#ifdef HAVE_MUSIC_ONLINE_METADATA
          || resetCache
#endif
          ;});
        if(stopping) return;
#ifdef HAVE_MUSIC_ONLINE_METADATA
        // Only this thread ever touches the cache. No network under mutex.
        if(resetCache){cache.Clear();resetCache=false;}
        if(!pending.id)continue;
#endif
        request=std::move(pending);pending=Request();
      }
      auto cancelled=[&]{return latest.load()!=request.id;};
      std::shared_ptr<const Result> value;
      try {
        auto local=resolver(request.root,request.relative,request.preferTimed,cancelled);
#ifdef HAVE_MUSIC_ONLINE_METADATA
        // Every local source wins, even unsynchronized text. Never send
        // a filename or path; only the four copied catalog signature fields.
        std::string dir,name;
        if(request.online && !Available(local.lyrics) && !cancelled() &&
           ValidSignature(request.signature) && !request.root.empty() && request.root.front()=='/' &&
           mp3library::SplitTrackPath(request.relative,dir,name) &&
           Regular(Join(request.root,request.relative)) && !cancelled()) {
          const auto remote=cache.Resolve(true,request.signature,request.preferTimed,fetch,cancelled);
          if(remote.status==ProviderStatus::Found) {
            local.lyrics=remote.lyrics;local.origin=Origin::Online;
          } else if(remote.status==ProviderStatus::Missing) local.online=OnlineOutcome::Missing;
          else if(remote.status==ProviderStatus::Mismatch) local.online=OnlineOutcome::Mismatch;
          else if(remote.status!=ProviderStatus::Cancelled) local.online=OnlineOutcome::Unavailable;
        }
#endif
        value=std::make_shared<const Result>(std::move(local));
      } catch(...) {}
      std::function<void()> hint;
      {
        std::lock_guard<std::mutex> lock(mutex);
        if(!stopping && !cancelled()) {
          snapshot.pending=false;snapshot.result=std::move(value);
          hint=completionHint;
        }
      }
      changed.notify_all();
      // Internal invalidation only, outside the worker mutex. The existing
      // main-thread event bus delivers the hint, never a borrowed lyric pointer.
      if(hint) { try { hint(); } catch(...) {} }
    }
  }
public:
  explicit Worker(Resolver resolve=ResolveLocal
#ifdef HAVE_MUSIC_ONLINE_METADATA
      ,LyricsFetch onlineFetch=LyricsHttps::Fetch
#endif
      ):resolver(std::move(resolve))
#ifdef HAVE_MUSIC_ONLINE_METADATA
      ,fetch(std::move(onlineFetch))
#endif
      {}
#ifdef HAVE_MUSIC_ONLINE_METADATA
  void ClearOnline() {
    std::lock_guard<std::mutex> lock(mutex);
    latest.store(0);pending=Request();snapshot=Snapshot();resetCache=true;changed.notify_all();
  }
#endif
  void SetCompletionHint(std::function<void()> hint) {
    std::lock_guard<std::mutex> lock(mutex);
    completionHint=std::move(hint);
  }
  Worker(const Worker&)=delete;
  Worker& operator=(const Worker&)=delete;
  ~Worker(){Stop();}
  std::uint64_t Submit(const std::string &root,const std::string &relative,bool preferTimed=true
#ifdef HAVE_MUSIC_ONLINE_METADATA
      ,const Signature &signature=Signature(),bool online=false
#endif
      ) {
    std::lock_guard<std::mutex> lock(mutex);
    if(stopping) return 0;
    if(!thread.joinable()) {
      try {thread=std::thread([this]{Run();});} catch(...) {return 0;}
    }
    if(++next==0)++next;
    pending.id=next;pending.root=root;pending.relative=relative;pending.preferTimed=preferTimed;
#ifdef HAVE_MUSIC_ONLINE_METADATA
    pending.signature=signature;pending.online=online;
#endif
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

// Playback publishes a copied track identity. A visible native lyrics view
// or an explicit current-track request submits work, never background polling.
// A remote request lasts only for the current track.
class Session {
  mutable std::mutex mutex;
  Worker worker;
  std::string root,relative;
  bool visible=false,preferTimed=true,externalRequested=false;
  std::int64_t catalogTrackId=0;
#ifdef HAVE_MUSIC_ONLINE_METADATA
  Signature signature;
  bool online=false;
#endif
  void Submit() {
    if((visible||externalRequested) && !root.empty() && !relative.empty()) worker.Submit(root,relative,preferTimed
#ifdef HAVE_MUSIC_ONLINE_METADATA
      ,signature,online
#endif
      );
  }
public:
  explicit Session(Worker::Resolver resolver=ResolveLocal
#ifdef HAVE_MUSIC_ONLINE_METADATA
      ,LyricsFetch fetch=LyricsHttps::Fetch
#endif
      ):worker(std::move(resolver)
#ifdef HAVE_MUSIC_ONLINE_METADATA
      ,std::move(fetch)
#endif
      ){}
#ifdef HAVE_MUSIC_ONLINE_METADATA
  void ConfigureOnline(bool enabled,bool reset=false) {
    std::lock_guard<std::mutex> lock(mutex);
    if(online==enabled && !reset)return;
    online=enabled;worker.ClearOnline();Submit();
  }
#endif
  void Track(const std::string &base,const std::string &path
#ifdef HAVE_MUSIC_ONLINE_METADATA
      ,const Signature &identity=Signature()
#endif
      ,std::int64_t catalogId=0) {
    std::lock_guard<std::mutex> lock(mutex);
    worker.Cancel();root=base;relative=path;
    catalogTrackId=catalogId;externalRequested=false;
#ifdef HAVE_MUSIC_ONLINE_METADATA
    signature=identity;
#endif
    Submit();
  }
  void View(bool show,bool prefer=true) {
    std::lock_guard<std::mutex> lock(mutex);
    if(visible==show && preferTimed==prefer)return;
    if(externalRequested && !show) {visible=false;return;}
    if(externalRequested && preferTimed==prefer && worker.Get().id) {visible=show;return;}
    worker.Cancel();visible=show;preferTimed=prefer;Submit();
  }
  Worker::Snapshot RequestCurrent(std::int64_t trackId,bool prefer) {
    std::lock_guard<std::mutex> lock(mutex);
    if(trackId<=0 || trackId!=catalogTrackId || root.empty() || relative.empty()) return {};
    if(!externalRequested) {
      externalRequested=true;
      if(!visible && preferTimed!=prefer) {
        preferTimed=prefer;worker.Cancel();
      }
    }
    auto snapshot=worker.Get();
    if(!snapshot.id) {Submit();snapshot=worker.Get();}
    return snapshot;
  }
  void SetCompletionHint(std::function<void()> hint) {worker.SetCompletionHint(std::move(hint));}
  Worker::Snapshot Get() const {return worker.Get();}
  void Stop() {worker.Stop();}
};
}
#endif
