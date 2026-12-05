// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_REPLAY_ARTWORK_H
#define VDR_MP3_MUSIC_REPLAY_ARTWORK_H
#include "music-artwork.h"
#include "music-prepared-artwork.h"
#include "music-still-pes.h"
#ifdef HAVE_MUSIC_ONLINE_COVERS
#include "music-online-cover.h"
#include "music-tags.h"
#ifdef HAVE_MUSIC_ONLINE_METADATA
#include "music-identify-catalog.h"
#endif
#endif
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <functional>
#include <list>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>

extern char **environ;

namespace mp3library {
enum class CoverMode { SD=0, HD=1, FullHD=2 };
enum class CoverPresentation { Centered, NowPlaying, NowPlayingPlain };

// Video-canvas coordinates, independent of the VDR skin. The future OSD
// maps this same information rectangle into the actual device OSD geometry.
struct NowPlayingLayout {
  int width,height,left,top,coverSize,infoLeft,infoRight;
};
inline NowPlayingLayout NowPlayingGeometry(CoverMode mode) {
  switch(mode) {
    case CoverMode::HD: return {1280,720,128,80,366,558,1216};
    case CoverMode::FullHD: return {1920,1080,192,120,550,836,1824};
    default: return {720,576,72,64,248,360,684};
  }
}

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
inline std::string CoverFilter(CoverMode mode,CoverPresentation presentation=CoverPresentation::Centered) {
  if(presentation!=CoverPresentation::Centered) {
    const auto l=NowPlayingGeometry(mode);
    const std::string canvas=std::to_string(l.width)+":"+std::to_string(l.height);
    const std::string small=std::to_string(l.width/4)+":"+std::to_string(l.height/4);
    const std::string cover=std::to_string(l.coverSize)+":"+std::to_string(l.coverSize);
    const std::string x=std::to_string(l.left)+"+("+std::to_string(l.coverSize)+"-w)/2";
    const std::string y=std::to_string(l.top)+"+("+std::to_string(l.coverSize)+"-h)/2";
    const std::string scale="scale="+cover+
      ":force_original_aspect_ratio=decrease:force_divisible_by=2:flags=lanczos,setsar=1";
    // Rounded alpha mask is rendered in the existing asynchronous artwork
    // worker. Preserve aspect ratio; no crop or OSD-thread image processing.
    const std::string radius="min(W,H)/30";
    const std::string rounded=",format=yuva420p,geq=lum='p(X,Y)':cb='p(X,Y)':cr='p(X,Y)':a='255*clip("+radius+"+0.5-hypot(max(0,"+radius+"-min(X,W-1-X)),max(0,"+radius+"-min(Y,H-1-Y))),0,1)'";
    const std::string background=presentation==CoverPresentation::NowPlayingPlain?
      ",drawbox=x=0:y=0:w=iw:h=ih:color=black:t=fill":
      ",boxblur=20:2,eq=contrast=0.65:brightness=-0.28:saturation=0.85";
    // The soft drop shadow is also composited once per still in the worker.
    // Even padding preserves the chroma sampling grid on MPEG-2 output.
    const int shadowPad=2*std::max(2,l.coverSize/100);
    const auto p=std::to_string(shadowPad),p2=std::to_string(2*shadowPad),half=std::to_string(shadowPad/2);
    return "split=2[ambient][album];[ambient]scale="+small+
      ":force_original_aspect_ratio=increase:force_divisible_by=2,crop="+small+background+",scale="+canvas+
      ":flags=bicubic,setsar=1[bg];[album]"+scale+rounded+",split=2[fg][shade];"
      "[shade]lut=y=16:u=128:v=128:a=val*0.55,pad=iw+"+p2+":ih+"+p2+":"+p+":"+p+
      ":color=black@0,boxblur=luma_radius=0:chroma_radius=0:alpha_radius="+half+
      ":alpha_power=2[shadow];[bg][shadow]overlay="+x+":"+y+"+"+half+
      "[under];[under][fg]overlay="+x+":"+y;
  }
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
// Validate the PNG header before exposing a generated thumbnail to a skin.
inline bool PreviewDimensions(const std::vector<unsigned char> &png,int &width,int &height) {
  if(png.size()<24 || !ArtworkMime(png.data(),png.size()) ||
     std::memcmp(png.data()+12,"IHDR",4)!=0 ||
     png[8]!=0 || png[9]!=0 || png[10]!=0 || png[11]!=13 ||
     std::memcmp(png.data(),"\x89PNG\r\n\x1a\n",8)!=0) return false;
  auto read32=[&](std::size_t i) {
    return (std::uint32_t(png[i])<<24)|(std::uint32_t(png[i+1])<<16)|
           (std::uint32_t(png[i+2])<<8)|std::uint32_t(png[i+3]);
  };
  const auto w=read32(16),h=read32(20);
  if(!w || !h || w>512 || h>512) return false;
  width=static_cast<int>(w); height=static_cast<int>(h);
  return true;
}
struct ReplayArtworkResult {
  std::uint64_t id=0;
  std::vector<unsigned char> mpeg,png,pixels; // mpeg is PES; pixels is 512x512 BGRA
  std::string previewPath;
  bool cacheHit=false,sourceCacheHit=false,persistentCacheHit=false;
};
class ReplayArtworkWorker {
  struct Request {
    std::uint64_t id=0;
    std::string root,relative,fallback,preparedCacheRoot;
#ifdef HAVE_MUSIC_ONLINE_COVERS
    std::string onlineCache;
    std::uint64_t onlineRevision=0;
#ifdef HAVE_MUSIC_ONLINE_METADATA
    std::string catalogPath,assignmentPath,source;
    bool autoIdentify=false;
#endif
#endif
    CoverMode mode=CoverMode::FullHD;
    CoverPresentation presentation=CoverPresentation::Centered;
    bool preview=false,publish=false,raw=false,catalog=false;
    std::function<void()> notify;
  };
  std::mutex mutex;
  std::condition_variable changed;
  std::thread thread;
  std::atomic<std::uint64_t> latest{0};
  std::atomic<bool> ready{false};
  bool stopping=false;
  std::uint64_t next=0;
  Request pending;
#ifdef HAVE_MUSIC_ONLINE_COVERS
  std::string onlineCache;
  std::atomic<std::uint64_t> onlineRevision{0};
#ifdef HAVE_MUSIC_ONLINE_METADATA
  std::string catalogPath,assignmentPath;
  bool autoIdentify=false;
  AutoAlbumCooldown autoCooldown;
#endif
#endif
  ReplayArtworkResult completed;
#ifdef HAVE_MUSIC_ONLINE_COVERS
  bool completedOnline=false;
  // Caller holds mutex. Preserve completion delivery for the existing
  // request, but never expose an invalidated online image to its consumer.
  void InvalidateOnlineLocked(){
    onlineRevision.fetch_add(1);
    if(completedOnline){
      completed.mpeg.clear();completed.png.clear();completed.pixels.clear();completed.previewPath.clear();
      completed.cacheHit=false;completedOnline=false;
    }
    changed.notify_all();
  }
#endif
  // One worker-owned entry (at most 8 MiB input + 8 MiB output).
  // Exact picture bytes and rendering mode identify it, not filename.
  Artwork cachedArt;
  CoverMode cachedMode=CoverMode::SD;
  CoverPresentation cachedPresentation=CoverPresentation::Centered;
  std::vector<unsigned char> cachedImage;
  bool cachedPreview=false,cachedRaw=false;
  // Catalog-only extension of the existing exact-byte render cache.
  // Same bounded render LRU. A local sidecar can also reuse its prepared
  // PNG after canonical path and full file-generation validation. Exact
  // byte matching remains the fallback for embedded/online/changed sources.
  struct CatalogPreview {
    Artwork art; std::vector<unsigned char> png;
    std::string path; struct stat stamp;
  };
  static bool SourceStamp(const std::string &path,struct stat &st,bool embedded=false) {
    return ArtworkRegular(path) && lstat(path.c_str(),&st)==0 &&
      S_ISREG(st.st_mode) && st.st_size>0 &&
      (embedded || static_cast<unsigned long long>(st.st_size)<=MaxArtworkBytes);
  }
  static std::string SourceIdentity(const std::string &path,bool embedded) {
    return embedded?"embedded:"+path:path;
  }
  static bool SameStamp(const struct stat &a,const struct stat &b) {
    return a.st_dev==b.st_dev && a.st_ino==b.st_ino && a.st_mode==b.st_mode &&
      a.st_uid==b.st_uid && a.st_gid==b.st_gid && a.st_size==b.st_size &&
      a.st_mtim.tv_sec==b.st_mtim.tv_sec && a.st_mtim.tv_nsec==b.st_mtim.tv_nsec &&
      a.st_ctim.tv_sec==b.st_ctim.tv_sec && a.st_ctim.tv_nsec==b.st_ctim.tv_nsec;
  }
  bool FindSidecarPreview(const std::string &path,const struct stat &stamp,std::vector<unsigned char> &out) {
    for(auto it=catalogPreviews.begin();it!=catalogPreviews.end();++it) {
      if(it->path==path && SameStamp(it->stamp,stamp)) {
        out=it->png;
        catalogPreviews.splice(catalogPreviews.begin(),catalogPreviews,it);
        return true;
      }
    }
    return false;
  }
  PreparedArtworkCache preparedCatalog;
  std::string preparedCacheRoot;
  std::list<CatalogPreview> catalogPreviews;
  std::size_t catalogPreviewBytes=0;
  static constexpr std::size_t CatalogPreviewBudget=32u*1024u*1024u;
  bool FindCatalogPreview(const Artwork &art,std::vector<unsigned char> &out,const std::string &path,const struct stat &stamp) {
    for(auto it=catalogPreviews.begin();it!=catalogPreviews.end();++it) {
      if(it->art.mime==art.mime && it->art.bytes==art.bytes) {
        out=it->png;
        if(!path.empty()) { it->path=path; it->stamp=stamp; }
        catalogPreviews.splice(catalogPreviews.begin(),catalogPreviews,it);
        return true;
      }
    }
    return false;
  }
  void RememberCatalogPreview(const Artwork &art,const std::vector<unsigned char> &out,const std::string &path,const struct stat &stamp) {
    const auto bytes=art.bytes.size()+out.size();
    if(bytes>CatalogPreviewBudget || out.empty()) return;
    while(!catalogPreviews.empty() && (catalogPreviews.size()>=64 ||
          catalogPreviewBytes>CatalogPreviewBudget-bytes)) {
      const auto &last=catalogPreviews.back();
      catalogPreviewBytes-=last.art.bytes.size()+last.png.size();
      catalogPreviews.pop_back();
    }
    catalogPreviews.push_front(CatalogPreview{art,out,path,stamp});
    catalogPreviewBytes+=bytes;
  }
  std::string previewDir;
  std::vector<std::string> previewFiles;

  struct Temp {
    std::string dir,input,output;
    ~Temp() {
      if(!input.empty()) unlink(input.c_str());
      if(!output.empty()) unlink(output.c_str());
      if(!dir.empty()) rmdir(dir.c_str());
    }
    bool Create(bool preview,bool raw) {
      char path[]="/tmp/vdr-mp3-art-XXXXXX";
      if(!mkdtemp(path)) return false;
      dir=path; input=dir+"/cover"; output=dir+(raw?"/preview.bgra":preview?"/preview.png":"/still.m2v");
      return true;
    }
  };
  bool Current(std::uint64_t id) const { return latest.load()==id; }
  template<class Valid>
  bool Convert(const Artwork &art,CoverMode mode,CoverPresentation presentation,bool preview,std::vector<unsigned char> &out,const Valid &valid,bool raw=false,bool catalog=false) {
    Temp tmp;
    if(!valid() || !tmp.Create(preview,raw)) return false;
    int fd=open(tmp.input.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
    if(fd<0) return false;
    std::size_t offset=0;
    while(offset<art.bytes.size() && valid()) {
      const ssize_t n=write(fd,art.bytes.data()+offset,art.bytes.size()-offset);
      if(n>0) offset+=static_cast<std::size_t>(n);
      else if(n<0 && errno==EINTR) continue;
      else break;
    }
    close(fd);
    if(offset!=art.bytes.size() || !valid()) return false;
    // Optional external converter; no shell, no user-derived options, no
    // network input. A private directory holds only this request's files.
    const char *format=art.mime=="image/png"?"png_pipe":art.mime=="image/jpeg"?"jpeg_pipe":"gif";
    const auto filter=raw?std::string("scale=512:512:force_original_aspect_ratio=decrease:flags=lanczos,format=bgra,pad=512:512:(ow-iw)/2:(oh-ih)/2:color=black@0,setsar=1"):
      preview?std::string("scale=512:512:force_original_aspect_ratio=decrease:flags=lanczos,setsar=1"):CoverFilter(mode,presentation);
    std::vector<const char *> args={"ffmpeg","-nostdin","-hide_banner","-loglevel","error",
      "-max_alloc","67108864","-protocol_whitelist","file,pipe","-threads","1",
      "-max_pixels","16777216","-f",format,"-i",tmp.input.c_str(),"-an","-filter_threads","1","-vf",
      filter.c_str(),"-frames:v","1"};
    if(raw) {
      const char *options[]={"-c:v","rawvideo","-pix_fmt","bgra","-threads","1","-f","rawvideo"};
      args.insert(args.end(),options,options+sizeof(options)/sizeof(options[0]));
    } else if(preview) {
      const char *options[]={"-c:v","png","-pix_fmt","rgba","-threads","1","-f","image2","-update","1"};
      args.insert(args.end(),options,options+sizeof(options)/sizeof(options[0]));
      if(catalog) { args.push_back("-compression_level"); args.push_back("1"); }
    } else {
      const char *options[]={"-c:v","mpeg2video","-q:v","2","-pix_fmt","yuv420p","-r","25","-threads","1","-f","mpeg2video"};
      args.insert(args.end(),options,options+sizeof(options)/sizeof(options[0]));
    }
    args.push_back(tmp.output.c_str()); args.push_back(nullptr);
    std::vector<char *> argv;
    for(const auto *arg:args) argv.push_back(const_cast<char *>(arg));
    pid_t pid=0;
    if(posix_spawnp(&pid,argv[0],nullptr,nullptr,argv.data(),environ)!=0) return false;
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    int status=0;
    for(;;) {
      const pid_t done=waitpid(pid,&status,WNOHANG);
      if(done==pid) break;
      if(done<0 && errno!=EINTR) return false;
      if(!valid() || std::chrono::steady_clock::now()>=deadline) {
        kill(pid,SIGKILL);
        while(waitpid(pid,&status,0)<0 && errno==EINTR) {}
        return false;
      }
      // Wait for cancellation or the bounded child-process exit check.
      std::unique_lock<std::mutex> lock(mutex);
      changed.wait_for(lock,std::chrono::milliseconds(20),[&]{return !valid();});
    }
    if(!WIFEXITED(status) || WEXITSTATUS(status)!=0 || !valid()) return false;
    fd=open(tmp.output.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0) return false;
    struct stat st;
    bool ok=fstat(fd,&st)==0 && S_ISREG(st.st_mode) && st.st_size>4 &&
      static_cast<unsigned long long>(st.st_size)<=MaxArtworkBytes;
    try { if(ok) out.resize(static_cast<std::size_t>(st.st_size)); }
    catch(...) { close(fd); throw; }
    offset=0;
    while(ok && offset<out.size() && valid()) {
      const ssize_t n=read(fd,out.data()+offset,out.size()-offset);
      if(n>0) offset+=static_cast<std::size_t>(n);
      else if(n<0 && errno==EINTR) continue;
      else ok=false;
    }
    close(fd);
    int width=0,height=0;
    const auto layout=Layout(mode);
    ok=ok && offset==out.size() && valid() &&
      (raw?out.size()==512u*512u*4u:preview?PreviewDimensions(out,width,height):
       StillDimensions(out,width,height) && width==layout.width && height==layout.height);
    if(ok && !preview) out=StillVideoPes(out);
    if(!ok || !valid()) { out.clear(); return false; }
    return true;
  }
  // Skin adapters consume a unique, private local file. All file creation,
  // deletion and writing happen on the worker, never on the OSD thread.
  // Keep a small grace window for the previous displayed preview.
  bool PublishPreview(const std::vector<unsigned char> &png,std::uint64_t id,std::string &path) {
    if(png.empty() || !Current(id)) return false;
    if(previewDir.empty()) {
      char dir[]="/tmp/vdr-mp3-preview-XXXXXX";
      if(!mkdtemp(dir)) return false;
      previewDir=dir;
    }
    const std::string name=previewDir+"/"+std::to_string(id)+".png";
    const int fd=open(name.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
    if(fd<0) return false;
    std::size_t offset=0;
    while(offset<png.size() && Current(id)) {
      const ssize_t n=write(fd,png.data()+offset,png.size()-offset);
      if(n>0) offset+=static_cast<std::size_t>(n);
      else if(n<0 && errno==EINTR) continue;
      else break;
    }
    const bool closed=close(fd)==0;
    if(!closed || offset!=png.size() || !Current(id)) { unlink(name.c_str()); return false; }
    try { previewFiles.push_back(name); } catch(...) { unlink(name.c_str()); throw; }
    while(previewFiles.size()>2) {
      unlink(previewFiles.front().c_str());
      previewFiles.erase(previewFiles.begin());
    }
    path=name;
    return true;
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
#ifdef HAVE_MUSIC_ONLINE_COVERS
      bool renderedOnline=false;
#endif
      try {
        Artwork art;
        // Check the configured canonical source identity again on the worker.
        char actual[PATH_MAX+1];
        const bool validRoot=realpath(request.root.c_str(),actual) && request.root==actual;
        std::string sidecarPath;
        struct stat sidecarStamp{};
        bool sourceEmbedded=false;
        // Keep the existing source precedence: each higher-priority candidate
        // is checked before a cached album sidecar can satisfy this request.
        const auto readSource=[&](const std::string &path,ArtworkOrigin origin,Artwork &image,bool embedded) {
          const auto read=[&]{return embedded?ReadEmbeddedArtwork(path,image):ReadArtworkFile(path,origin,image);};
          if(!request.catalog) return read();
          struct stat before{},after{};
          const bool stamped=SourceStamp(path,before,embedded);
          const auto identity=SourceIdentity(path,embedded);
          if(stamped && FindSidecarPreview(identity,before,result.png)) {
            result.cacheHit=result.sourceCacheHit=true;
            return true;
          }
          if(stamped && !request.preparedCacheRoot.empty()) {
            const auto key=PreparedArtworkCache::Key(identity,before);
            int width=0,height=0;
            if(preparedCatalog.Get(request.preparedCacheRoot,key,result.png) &&
               PreviewDimensions(result.png,width,height) &&
               SourceStamp(path,after,embedded) && SameStamp(before,after)) {
              result.cacheHit=result.sourceCacheHit=result.persistentCacheHit=true;
              RememberCatalogPreview(Artwork{},result.png,identity,before);
              return true;
            }
            result.png.clear();
          }
          if(!read()) return false;
          if(stamped && SourceStamp(path,after,embedded) && SameStamp(before,after)) {
            sidecarPath=path; sidecarStamp=after;sourceEmbedded=embedded;
          }
          return true;
        };
        const auto readSidecar=[&](const std::string &path,ArtworkOrigin origin,Artwork &image) {
          return readSource(path,origin,image,false);
        };
        const auto readEmbedded=[&](const std::string &path,Artwork &image) {
#ifdef HAVE_MUSIC_TAGLIB
          return readSource(path,ArtworkOrigin::Embedded,image,true);
#else
          (void)path;(void)image;return false;
#endif
        };
        bool found=validRoot && ReadArtworkWithReaders(request.root,request.relative,art,readSidecar,readEmbedded);
#ifdef HAVE_MUSIC_ONLINE_COVERS
        auto onlineCurrent=[&]{return Current(request.id)&&request.onlineRevision==onlineRevision.load();};
        bool onlineFound=false;
        if(validRoot && !found && !request.onlineCache.empty() && onlineCurrent()) {
          std::string dir,name;
          if(SplitTrackPath(request.relative,dir,name)) {
            const auto path=ArtworkJoin(request.root,request.relative);
            if(ArtworkRegular(path)) {
              auto release=ReadMusicReleaseMbid(path);
#ifdef HAVE_MUSIC_ONLINE_METADATA
              if(release.empty() && onlineCurrent() && !request.assignmentPath.empty()) {
                // Malformed/conflicting explicit tags must not fall through.
                TagLib::FileRef ref(path.c_str(),false);
                if(!ref.isNull() && ref.file() && ref.file()->isValid() &&
                   ref.file()->properties().value("MUSICBRAINZ_ALBUMID").size()==0) {
                  release=SavedAlbumRelease(request.catalogPath,request.assignmentPath,
                    request.source,request.root,request.relative,[&]{return !onlineCurrent();});
                  if(release.empty() && request.autoIdentify && !request.preview && onlineCurrent())
                    release=AutoAlbumRelease(request.catalogPath,request.assignmentPath,
                      request.source,request.root,request.relative,autoCooldown,[&]{return !onlineCurrent();});
                }
              }
#endif
              if(!release.empty() && onlineCurrent()) {
                OnlineCoverCache cache;
                if(cache.Open(request.onlineCache)) {
                  // A catalog/Home request must not wait on a remote
                  // provider. Existing cached online covers remain eligible.
                  // Native replay and native preview keep their policy.
                  const CoverFetch fetch=request.catalog?CoverFetch{}:CoverFetch(CoverHttps::Fetch);
                  found=onlineFound=ResolveOnlineCover(true,cache,release,art,std::time(nullptr),fetch,
                    [&]{return !onlineCurrent();})==OnlineCoverStatus::Found;
                }
              }
            }
          }
        }
#endif
        // Retry the configured default even if the primary image was
        // recognized by signature but failed to decode. Keep every attempt
        // on this worker and never publish a superseded request.
        auto &output=request.raw?result.pixels:request.preview?result.png:result.mpeg;
        auto render=[&](Artwork &image,bool online) {
          const auto valid=[&]{
#ifdef HAVE_MUSIC_ONLINE_COVERS
            return Current(request.id)&&(!online||onlineCurrent());
#else
            (void)online;
            return Current(request.id);
#endif
          };
          if(!valid()) return false;
          if(request.catalog) {
            if(result.sourceCacheHit) return valid();
            // Do not remember a file identity if it changed after the read.
            struct stat current{};
            if(!sidecarPath.empty() && (!SourceStamp(sidecarPath,current,sourceEmbedded) || !SameStamp(sidecarStamp,current))) sidecarPath.clear();
            const auto identity=sidecarPath.empty()?std::string():SourceIdentity(sidecarPath,sourceEmbedded);
            const auto rememberPrepared=[&]{
              struct stat fresh{};
              if(valid() && !sidecarPath.empty() && !request.preparedCacheRoot.empty() &&
                 SourceStamp(sidecarPath,fresh,sourceEmbedded) && SameStamp(sidecarStamp,fresh))
                preparedCatalog.Put(request.preparedCacheRoot,PreparedArtworkCache::Key(identity,fresh),output);
            };
            if(FindCatalogPreview(image,output,identity,sidecarStamp)) {
              result.cacheHit=true;rememberPrepared();return valid();
            }
            if(!Convert(image,request.mode,request.presentation,true,output,valid,false,true)) return false;
            if(valid()) {RememberCatalogPreview(image,output,identity,sidecarStamp);rememberPrepared();}
            return valid();
          }
          if(!cachedImage.empty() && request.preview==cachedPreview && request.raw==cachedRaw && request.mode==cachedMode && request.presentation==cachedPresentation &&
             image.mime==cachedArt.mime && image.bytes==cachedArt.bytes) {
            output=cachedImage;
            result.cacheHit=true;
            return true;
          }
          if(Convert(image,request.mode,request.presentation,request.preview,output,valid,request.raw)) {
            if(valid()) {
              cachedArt=std::move(image); cachedMode=request.mode;
              cachedPreview=request.preview; cachedRaw=request.raw; cachedPresentation=request.presentation; cachedImage=output;
            }
            return true;
          }
          output.clear();
          // Conversion failure only: StillPicture returns void, so no
          // reliable device-level auto-negotiation is possible.
          if(!request.preview && request.mode!=CoverMode::SD && valid())
            if(Convert(image,CoverMode::SD,request.presentation,false,output,valid)) return true;
          output.clear();
          return false;
        };
#ifdef HAVE_MUSIC_ONLINE_COVERS
        if(onlineFound&&!onlineCurrent())found=false;
        bool rendered=found && render(art,onlineFound);
#else
        bool rendered=found && render(art,false);
#endif
#ifdef HAVE_MUSIC_ONLINE_COVERS
        if(onlineFound&&!onlineCurrent()){output.clear();rendered=false;result.cacheHit=false;}
        renderedOnline=onlineFound&&rendered;
#endif
        if(!rendered && !request.fallback.empty() && Current(request.id)) {
          Artwork fallback;
          if(realpath(request.fallback.c_str(),actual) &&
             ReadArtworkFile(actual,ArtworkOrigin::BackgroundFile,fallback) &&
             (!found || fallback.mime!=art.mime || fallback.bytes!=art.bytes))
            render(fallback,false);
        }
        if(request.publish && !result.png.empty()) PublishPreview(result.png,request.id,result.previewPath);
      } catch(...) { result.mpeg.clear(); result.png.clear(); result.pixels.clear(); result.previewPath.clear(); }
      bool published=false;
      {
        std::lock_guard<std::mutex> lock(mutex);
        if(!stopping && Current(request.id)) {
#ifdef HAVE_MUSIC_ONLINE_COVERS
          if(renderedOnline&&request.onlineRevision!=onlineRevision.load()){
            result.mpeg.clear();result.png.clear();result.pixels.clear();result.previewPath.clear();result.cacheHit=false;
            renderedOnline=false;
          }
          completedOnline=renderedOnline;
#endif
          completed=std::move(result); ready.store(true);published=true;
        }
      }
      changed.notify_all();
      // Notify outside worker locks. Consumers must guard their lifetime.
      if(published && request.notify) try {request.notify();} catch(...) {}
    }
  }
  std::uint64_t Enqueue(const std::string &root,const std::string &relative,const std::string &fallback,CoverMode mode,bool preview,bool publish,const std::string &source,CoverPresentation presentation,std::function<void()> notify,bool raw=false,bool catalog=false) {
    std::lock_guard<std::mutex> lock(mutex);
    if(stopping || root.empty() || relative.empty()) return 0;
    if(!thread.joinable()) {
      try { thread=std::thread([this]{Run();}); } catch(...) { return 0; }
    }
    if(++next==0) ++next;
    pending.id=next; pending.root=root; pending.relative=relative; pending.fallback=fallback; pending.mode=mode; pending.presentation=presentation; pending.preview=preview; pending.publish=publish;pending.raw=raw;pending.catalog=catalog;pending.notify=std::move(notify);
#ifdef HAVE_MUSIC_ONLINE_COVERS
    pending.onlineCache=onlineCache; pending.onlineRevision=onlineRevision.load();
#ifdef HAVE_MUSIC_ONLINE_METADATA
    pending.catalogPath=catalogPath; pending.assignmentPath=assignmentPath; pending.source=source;
    pending.autoIdentify=autoIdentify;
#endif
#endif
    pending.preparedCacheRoot=preparedCacheRoot;
    (void)source;
    latest=next; completed=ReplayArtworkResult(); ready=false;
#ifdef HAVE_MUSIC_ONLINE_COVERS
    completedOnline=false;
#endif
    changed.notify_all();
    return next;
  }
public:
  ReplayArtworkWorker()=default;
  void ConfigurePreparedCache(const std::string &root) {
    std::lock_guard<std::mutex> lock(mutex);
    preparedCacheRoot=root;
  }
#ifdef HAVE_MUSIC_ONLINE_COVERS
  void ConfigureOnlineCache(const std::string &path) {
    std::lock_guard<std::mutex> lock(mutex);
    if(onlineCache!=path){onlineCache=path;InvalidateOnlineLocked();}
  }
#endif
#ifdef HAVE_MUSIC_ONLINE_METADATA
  void ConfigureAssignments(const std::string &catalog,const std::string &assignments,bool automatic=false) {
    std::lock_guard<std::mutex> lock(mutex);
    if(catalogPath!=catalog||assignmentPath!=assignments||autoIdentify!=automatic){
      catalogPath=catalog; assignmentPath=assignments;autoIdentify=automatic;InvalidateOnlineLocked();
    }
  }
#endif
  ~ReplayArtworkWorker() { Stop(); }
  ReplayArtworkWorker(const ReplayArtworkWorker&)=delete;
  ReplayArtworkWorker& operator=(const ReplayArtworkWorker&)=delete;
  std::uint64_t Submit(const std::string &root,const std::string &relative,const std::string &fallback="",CoverMode mode=CoverMode::FullHD,const std::string &source="",CoverPresentation presentation=CoverPresentation::Centered,std::function<void()> notify={}) {
    return Enqueue(root,relative,fallback,mode,false,false,source,presentation,std::move(notify));
  }
  // A menu must own a separate worker instance so navigation cannot
  // supersede the audio player's artwork requests.
  std::uint64_t SubmitPreview(const std::string &root,const std::string &relative,const std::string &fallback="",bool publish=false,const std::string &source="") {
    return Enqueue(root,relative,fallback,CoverMode::FullHD,true,publish,source,CoverPresentation::Centered,{});
  }
  // External catalog covers: full 512px PNG previews, local or already cached sources.
  // No network fetch, no change to the native replay/preview cache.
  std::uint64_t SubmitCatalogPreview(const std::string &root,const std::string &relative,const std::string &source="") {
    return Enqueue(root,relative,"",CoverMode::FullHD,true,false,source,CoverPresentation::Centered,{},false,true);
  }
  // Native OSD receives bounded, already decoded pixels. No OSD-thread I/O.
  std::uint64_t SubmitPixels(const std::string &root,const std::string &relative,const std::string &source="") {
    return Enqueue(root,relative,"",CoverMode::FullHD,true,false,source,CoverPresentation::Centered,{},true);
  }
  void Cancel(std::uint64_t id) {
    std::lock_guard<std::mutex> lock(mutex);
    if(id && Current(id)) {
      latest=0; pending=Request(); completed=ReplayArtworkResult(); ready=false;
#ifdef HAVE_MUSIC_ONLINE_COVERS
      completedOnline=false;
#endif
      changed.notify_all();
    }
  }
  bool HasCompletion() const { return ready.load(); }
  bool Take(std::uint64_t id,ReplayArtworkResult &result) {
    std::lock_guard<std::mutex> lock(mutex);
    if(!id || completed.id!=id) return false;
    result=std::move(completed); completed=ReplayArtworkResult(); ready=false;
#ifdef HAVE_MUSIC_ONLINE_COVERS
    completedOnline=false;
#endif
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
#ifdef HAVE_MUSIC_ONLINE_COVERS
      completedOnline=false;
#endif
    }
    changed.notify_all();
    if(thread.joinable()) thread.join();
    cachedArt=Artwork(); cachedImage.clear(); catalogPreviews.clear(); catalogPreviewBytes=0;
    for(const auto &file:previewFiles) unlink(file.c_str());
    previewFiles.clear();
    if(!previewDir.empty()) rmdir(previewDir.c_str());
    previewDir.clear();
  }
};
}
#endif
