// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_REPLAY_ARTWORK_H
#define VDR_MP3_MUSIC_REPLAY_ARTWORK_H
#include "music-artwork.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>

extern char **environ;

namespace mp3library {
enum class CoverMode { SD=0, HD=1, FullHD=2 };

struct CoverLayout {
  int width,height,coverSize,top;
  CoverLayout(int w,int h,int c,int t):width(w),height(h),coverSize(c),top(t) {}
};
inline CoverLayout Layout(CoverMode mode) {
  switch(mode) {
    case CoverMode::HD: return CoverLayout(1280,720,540,60);
    case CoverMode::FullHD: return CoverLayout(1920,1080,810,90);
    default: return CoverLayout(720,576,576,0);
  }
}
inline std::string CoverFilter(CoverMode mode) {
  if(mode==CoverMode::SD)
    return "scale=720:576:force_original_aspect_ratio=decrease,pad=720:576:(ow-iw)/2:(oh-ih)/2,setsar=1";
  const auto l=Layout(mode);
  const std::string canvas=std::to_string(l.width)+":"+std::to_string(l.height);
  const std::string small=std::to_string(l.width/4)+":"+std::to_string(l.height/4);
  const std::string cover=std::to_string(l.coverSize)+":"+std::to_string(l.coverSize);
  // Blur at quarter size, then upscale for an inexpensive ambient backdrop.
  // The original cover remains sharp, uncropped, with replay-OSD clearance.
  return "split=2[ambient][album];[ambient]scale="+small+
    ":force_original_aspect_ratio=increase:force_divisible_by=2,crop="+small+
    ",boxblur=16:2,eq=brightness=-0.18:saturation=0.7,scale="+canvas+
    ":flags=bicubic,setsar=1[bg];[album]scale="+cover+
    ":force_original_aspect_ratio=decrease:force_divisible_by=2:flags=lanczos,setsar=1[fg];"
    "[bg][fg]overlay=(W-w)/2:"+std::to_string(l.top)+"+("+std::to_string(l.coverSize)+"-h)/2";
}
inline bool StillDimensions(const std::vector<unsigned char> &mpeg,int &width,int &height) {
  if(mpeg.size()<7 || mpeg[0] || mpeg[1] || mpeg[2]!=1 || mpeg[3]!=0xb3) return false;
  width=(mpeg[4]<<4)|(mpeg[5]>>4);
  height=((mpeg[5]&15)<<8)|mpeg[6];
  return width>0 && height>0;
}
struct ReplayArtworkResult {
  std::uint64_t id=0;
  std::vector<unsigned char> mpeg;
  bool cacheHit=false;
};
class ReplayArtworkWorker {
  struct Request {
    std::uint64_t id=0;
    std::string root,relative,fallback;
    CoverMode mode=CoverMode::FullHD;
  };
  std::mutex mutex;
  std::condition_variable changed;
  std::thread thread;
  std::atomic<std::uint64_t> latest{0};
  std::atomic<bool> ready{false};
  bool stopping=false;
  std::uint64_t next=0;
  Request pending;
  ReplayArtworkResult completed;
  // One worker-owned entry (at most 8 MiB input + 8 MiB output).
  // Exact picture bytes and rendering mode identify it, not filename.
  Artwork cachedArt;
  CoverMode cachedMode=CoverMode::SD;
  std::vector<unsigned char> cachedMpeg;

  struct Temp {
    std::string dir,input,output;
    ~Temp() {
      if(!input.empty()) unlink(input.c_str());
      if(!output.empty()) unlink(output.c_str());
      if(!dir.empty()) rmdir(dir.c_str());
    }
    bool Create() {
      char path[]="/tmp/vdr-mp3-art-XXXXXX";
      if(!mkdtemp(path)) return false;
      dir=path; input=dir+"/cover"; output=dir+"/still.m2v";
      return true;
    }
  };
  bool Current(std::uint64_t id) const { return latest.load()==id; }
  bool Convert(const Artwork &art,std::uint64_t id,CoverMode mode,std::vector<unsigned char> &out) {
    Temp tmp;
    if(!Current(id) || !tmp.Create()) return false;
    int fd=open(tmp.input.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
    if(fd<0) return false;
    std::size_t offset=0;
    while(offset<art.bytes.size() && Current(id)) {
      const ssize_t n=write(fd,art.bytes.data()+offset,art.bytes.size()-offset);
      if(n>0) offset+=static_cast<std::size_t>(n);
      else if(n<0 && errno==EINTR) continue;
      else break;
    }
    close(fd);
    if(offset!=art.bytes.size() || !Current(id)) return false;
    // Optional external converter; no shell, no user-derived options, no
    // network input. A private directory holds only this request's files.
    const char *format=art.mime=="image/png"?"png_pipe":art.mime=="image/jpeg"?"jpeg_pipe":"gif";
    const auto filter=CoverFilter(mode);
    const char *args[]={"ffmpeg","-nostdin","-hide_banner","-loglevel","error",
      "-max_alloc","67108864","-protocol_whitelist","file,pipe","-threads","1",
      "-max_pixels","16777216","-f",format,"-i",tmp.input.c_str(),"-an","-filter_threads","1","-vf",
      filter.c_str(),
      "-frames:v","1","-c:v","mpeg2video","-q:v","2","-pix_fmt","yuv420p","-r","25","-threads","1",
      "-f","mpeg2video",tmp.output.c_str(),nullptr};
    char *argv[sizeof(args)/sizeof(args[0])];
    for(std::size_t i=0;i<sizeof(args)/sizeof(args[0]);++i) argv[i]=const_cast<char *>(args[i]);
    pid_t pid=0;
    if(posix_spawnp(&pid,argv[0],nullptr,nullptr,argv,environ)!=0) return false;
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    int status=0;
    for(;;) {
      const pid_t done=waitpid(pid,&status,WNOHANG);
      if(done==pid) break;
      if(done<0 && errno!=EINTR) return false;
      if(!Current(id) || std::chrono::steady_clock::now()>=deadline) {
        kill(pid,SIGKILL);
        while(waitpid(pid,&status,0)<0 && errno==EINTR) {}
        return false;
      }
      // Wait for cancellation or the bounded child-process exit check.
      std::unique_lock<std::mutex> lock(mutex);
      changed.wait_for(lock,std::chrono::milliseconds(20),[&]{return !Current(id);});
    }
    if(!WIFEXITED(status) || WEXITSTATUS(status)!=0 || !Current(id)) return false;
    fd=open(tmp.output.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0) return false;
    struct stat st;
    bool ok=fstat(fd,&st)==0 && S_ISREG(st.st_mode) && st.st_size>4 &&
      static_cast<unsigned long long>(st.st_size)<=MaxArtworkBytes;
    try { if(ok) out.resize(static_cast<std::size_t>(st.st_size)); }
    catch(...) { close(fd); throw; }
    offset=0;
    while(ok && offset<out.size() && Current(id)) {
      const ssize_t n=read(fd,out.data()+offset,out.size()-offset);
      if(n>0) offset+=static_cast<std::size_t>(n);
      else if(n<0 && errno==EINTR) continue;
      else ok=false;
    }
    close(fd);
    int width=0,height=0;
    const auto layout=Layout(mode);
    ok=ok && offset==out.size() && Current(id) && StillDimensions(out,width,height) &&
      width==layout.width && height==layout.height;
    if(!ok) out.clear();
    return ok;
  }
  void Run() {
    for(;;) {
      Request request;
      {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock,[this]{return stopping || pending.id!=0;});
        if(stopping) return;
        request=std::move(pending); pending=Request();
      }
      ReplayArtworkResult result;
      result.id=request.id;
      try {
        Artwork art;
        // Check the configured canonical source identity again on the worker.
        char actual[PATH_MAX+1];
        bool found=realpath(request.root.c_str(),actual) && request.root==actual &&
                   ReadArtwork(request.root,request.relative,art);
        // Retry the configured default even if the primary image was
        // recognized by signature but failed to decode. Keep every attempt
        // on this worker and never publish a superseded request.
        auto render=[&](Artwork &image) {
          if(!Current(request.id)) return false;
          if(!cachedMpeg.empty() && request.mode==cachedMode &&
             image.mime==cachedArt.mime && image.bytes==cachedArt.bytes) {
            result.mpeg=cachedMpeg;
            result.cacheHit=true;
            return true;
          }
          if(Convert(image,request.id,request.mode,result.mpeg)) {
            if(Current(request.id)) {
              cachedArt=std::move(image); cachedMode=request.mode; cachedMpeg=result.mpeg;
            }
            return true;
          }
          result.mpeg.clear();
          // Conversion failure only: StillPicture returns void, so no
          // reliable device-level auto-negotiation is possible.
          if(request.mode!=CoverMode::SD && Current(request.id))
            if(Convert(image,request.id,CoverMode::SD,result.mpeg)) return true;
          result.mpeg.clear();
          return false;
        };
        const bool rendered=found && render(art);
        if(!rendered && !request.fallback.empty() && Current(request.id)) {
          Artwork fallback;
          if(realpath(request.fallback.c_str(),actual) &&
             ReadArtworkFile(actual,ArtworkOrigin::BackgroundFile,fallback) &&
             (!found || fallback.mime!=art.mime || fallback.bytes!=art.bytes))
            render(fallback);
        }
      } catch(...) { result.mpeg.clear(); }
      {
        std::lock_guard<std::mutex> lock(mutex);
        if(!stopping && Current(request.id)) {
          completed=std::move(result); ready.store(true);
        }
      }
      changed.notify_all();
    }
  }
public:
  ReplayArtworkWorker()=default;
  ~ReplayArtworkWorker() { Stop(); }
  ReplayArtworkWorker(const ReplayArtworkWorker&)=delete;
  ReplayArtworkWorker& operator=(const ReplayArtworkWorker&)=delete;
  std::uint64_t Submit(const std::string &root,const std::string &relative,const std::string &fallback="",CoverMode mode=CoverMode::FullHD) {
    std::lock_guard<std::mutex> lock(mutex);
    if(stopping || root.empty() || relative.empty()) return 0;
    if(!thread.joinable()) {
      try { thread=std::thread([this]{Run();}); } catch(...) { return 0; }
    }
    if(++next==0) ++next;
    pending.id=next; pending.root=root; pending.relative=relative; pending.fallback=fallback; pending.mode=mode;
    latest=next; completed=ReplayArtworkResult(); ready=false;
    changed.notify_all();
    return next;
  }
  void Cancel(std::uint64_t id) {
    std::lock_guard<std::mutex> lock(mutex);
    if(id && Current(id)) {
      latest=0; pending=Request(); completed=ReplayArtworkResult(); ready=false;
      changed.notify_all();
    }
  }
  bool HasCompletion() const { return ready.load(); }
  bool Take(std::uint64_t id,ReplayArtworkResult &result) {
    std::lock_guard<std::mutex> lock(mutex);
    if(!id || completed.id!=id) return false;
    result=std::move(completed); completed=ReplayArtworkResult(); ready=false;
    return true;
  }
  bool Wait(std::uint64_t id,std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex);
    changed.wait_for(lock,timeout,[&]{return stopping || !Current(id) || completed.id==id;});
    return id && completed.id==id;
  }
  void Stop() {
    {
      std::lock_guard<std::mutex> lock(mutex);
      stopping=true; latest=0; pending=Request(); completed=ReplayArtworkResult(); ready=false;
    }
    changed.notify_all();
    if(thread.joinable()) thread.join();
    cachedArt=Artwork(); cachedMpeg.clear();
  }
};
}
#endif
