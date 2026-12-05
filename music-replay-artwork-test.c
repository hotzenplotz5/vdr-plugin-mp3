// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include "music-replay-artwork.h"
#include "music-replay-view.h"

// Independent strict parser: reject ES, zero/unbounded lengths, wrong
// stream IDs and truncated packets; reconstruct exact original payload.
static std::vector<unsigned char> Payload(const std::vector<unsigned char> &pes) {
  std::vector<unsigned char> es;
  for(std::size_t off=0;off<pes.size();) {
    assert(pes.size()-off>=9);
    const auto *p=pes.data()+off;
    assert(p[0]==0 && p[1]==0 && p[2]==1 && p[3]==0xe0);
    const std::size_t n=(std::size_t(p[4])<<8)|p[5];
    assert(n>3 && n+6<=pes.size()-off);
    assert(p[6]==0x80 && p[7]==0 && p[8]==0);
    es.insert(es.end(),p+9,p+6+n);
    off+=6+n;
  }
  return es;
}

int main(int argc,char **argv) {
  using namespace mp3library;
  assert(argc==2);
  assert(ReplayFileFormat("track.FlAc")=="FLAC" && ReplayFileFormat("song.opus")=="OPUS");
  assert(ReplayFileFormat("noextension").empty() && ReplayFileFormat("file.unknown").empty());
  assert(InitialReplayView(1,false,2,true)==1);
  assert(InitialReplayView(1,true,-1,true)==1);
  assert(InitialReplayView(1,true,2,true)==2);
  assert(InitialReplayView(1,true,-1,false)==0);
  assert(NextReplayView(0,true)==1 && NextReplayView(1,true)==2 && NextReplayView(2,true)==0);
  assert(NextReplayView(0,false)==2 && NextReplayView(2,false)==0);
  assert(StillVideoPes({}).empty());
  for(const std::size_t n:{1u,65531u,65532u,65533u,131064u,131065u}) {
    std::vector<unsigned char> es(n);
    for(std::size_t i=0;i<n;++i) es[i]=static_cast<unsigned char>(i*31);
    assert(Payload(StillVideoPes(es))==es);
  }
  std::puts("MPEG video PES packet lengths and exact payload roundtrip passed");
  char tmp[]="/tmp/vdr-mp3-replay-artwork-test-XXXXXX";
  assert(mkdtemp(tmp));
  const std::string root=tmp;
  std::ofstream(root+"/song.mp3").put('x');
  std::ifstream in(argv[1],std::ios::binary);
  std::ofstream out(root+"/cover.png",std::ios::binary);
  out<<in.rdbuf(); out.close(); assert(out.good());
  ReplayArtworkWorker worker;
  std::mutex notifyMutex;
  std::condition_variable notified;
  bool completed=false;
  auto obsolete=worker.Submit(root,"song.mp3");
  assert(obsolete);
  auto id=worker.Submit(root,"song.mp3","",CoverMode::FullHD,"",CoverPresentation::Centered,[&]{
    std::lock_guard<std::mutex> guard(notifyMutex);completed=true;notified.notify_all();
  });
  {
    std::unique_lock<std::mutex> lock(notifyMutex);
    assert(notified.wait_for(lock,std::chrono::seconds(10),[&]{return completed;}));
  }
  assert(id && id!=obsolete);
  assert(worker.Wait(id,std::chrono::seconds(10)));
  ReplayArtworkResult result;
  assert(!worker.Take(obsolete,result));
  assert(worker.Take(id,result) && result.mpeg.size()>4);
  int width=0,height=0;
  assert(StillDimensions(Payload(result.mpeg),width,height) && width==1920 && height==1080);
  const auto firstMpeg=result.mpeg;
  id=worker.Submit(root,"song.mp3");
  assert(worker.Wait(id,std::chrono::seconds(10)));
  assert(worker.Take(id,result) && result.cacheHit && result.mpeg==firstMpeg);
  for(const auto mode:{CoverMode::HD,CoverMode::SD}) {
    id=worker.Submit(root,"song.mp3","",mode);
    assert(worker.Wait(id,std::chrono::seconds(12)));
    assert(worker.Take(id,result) && !result.cacheHit);
    const auto layout=Layout(mode);
    assert(StillDimensions(Payload(result.mpeg),width,height) && width==layout.width && height==layout.height);
  }
  std::puts("music replay artwork full HD, HD and SD dimensions and cache reuse passed");
  // Geometry reserves the right column; every presentation is a distinct
  // cache identity even if the source picture and resolution are unchanged.
  for(const auto mode:{CoverMode::FullHD,CoverMode::HD,CoverMode::SD}) {
    const auto g=NowPlayingGeometry(mode);
    const auto l=Layout(mode);
    assert(g.width==l.width && g.height==l.height);
    assert(g.left>=0 && g.top>=0 && g.coverSize>0);
    assert(g.left+g.coverSize<g.infoLeft && g.infoLeft<g.infoRight && g.infoRight<g.width);
    assert(g.top+g.coverSize<g.height);
    id=worker.Submit(root,"song.mp3","",mode,"",CoverPresentation::NowPlaying);
    assert(worker.Wait(id,std::chrono::seconds(12)) && worker.Take(id,result));
    assert(!result.cacheHit && StillDimensions(Payload(result.mpeg),width,height));
    assert(width==g.width && height==g.height);
    const auto modern=result.mpeg;
    id=worker.Submit(root,"song.mp3","",mode,"",CoverPresentation::NowPlaying);
    assert(worker.Wait(id,std::chrono::seconds(12)) && worker.Take(id,result));
    assert(result.cacheHit && result.mpeg==modern);
    id=worker.Submit(root,"song.mp3","",mode,"",CoverPresentation::NowPlayingPlain);
    assert(worker.Wait(id,std::chrono::seconds(12)) && worker.Take(id,result));
    assert(!result.cacheHit && result.mpeg!=modern);
    assert(StillDimensions(Payload(result.mpeg),width,height) && width==g.width && height==g.height);
  }
  id=worker.Submit(root,"song.mp3");
  assert(worker.Wait(id,std::chrono::seconds(12)) && worker.Take(id,result));
  assert(!result.cacheHit && result.mpeg==firstMpeg);
  assert(MoveReplayFocus(PlayPause,1,0,true,false)==Stop);
  assert(MoveReplayFocus(PlayPause,0,1,true,false)==ViewCover);
  assert(MoveReplayFocus(ViewPlayer,1,0,false,false)==ViewCover);
  assert(MoveReplayFocus(Previous,-1,0,true,false)==Next);
  assert(MoveReplayFocus(Previous,1,0,true,true)==Stop);
  assert(!ReplayButtonEnabled(ViewLyrics,false,false));
  assert(!ReplayButtonEnabled(SeekForward,true,true));
  assert(MoveReplayFocus(ViewCover,0,-1,true,true)==Previous ||
         MoveReplayFocus(ViewCover,0,-1,true,true)==Stop);
  for(int i=0;i<ReplayButtonCount;++i)for(int dx=-1;dx<=1;++dx)
    for(int dy=-1;dy<=1;++dy)
      assert(ReplayButtonEnabled(MoveReplayFocus(i,dx,dy,false,true),false,true));
  std::puts("music replay control focus grid and disabled actions passed");
  const auto typeHD=ModernType(560,500),typeSD=ModernType(300,300);
  assert(typeHD.body>typeSD.body && typeHD.title>typeHD.body && typeHD.margin>typeSD.margin);
  const auto measure=[](const std::string &s){return static_cast<int>(s.size());};
  assert(FitReplayText("short",5,measure)=="short");
  assert(FitReplayText("abcdef",5,measure)=="ab\xE2\x80\xA6");
  assert(FitReplayText("\xC3\x84\xC3\x96\xC3\x9C",5,measure)=="\xC3\x84\xE2\x80\xA6");
  assert(FitReplayText("abc",1,measure).empty());
  std::puts("music replay modern typography and UTF-8 ellipsis passed");
  std::puts("music replay artwork Now Playing geometry and presentation cache passed");
  const auto cancelled=worker.Submit(root,"song.mp3");
  worker.Cancel(cancelled);
  assert(!worker.Take(cancelled,result));
  id=worker.Submit(root,"missing.mp3");
  assert(worker.Wait(id,std::chrono::seconds(10)));
  assert(worker.Take(id,result) && result.mpeg.empty());
  // An existing track with no cover must not reuse the last rendered image.
  assert(rename((root+"/cover.png").c_str(),(root+"/default.png").c_str())==0);
  id=worker.Submit(root,"song.mp3");
  assert(worker.Wait(id,std::chrono::seconds(12)) && worker.Take(id,result));
  assert(result.mpeg.empty() && !result.cacheHit);
  // Signature recognition alone is not proof that an image decodes.
  const unsigned char broken[]={137,80,78,71,13,10,26,10};
  {
    std::ofstream invalid(root+"/cover.png",std::ios::binary);
    invalid.write(reinterpret_cast<const char *>(broken),sizeof(broken));
    assert(invalid.good());
  }
  id=worker.Submit(root,"song.mp3");
  assert(worker.Wait(id,std::chrono::seconds(12)) && worker.Take(id,result));
  assert(result.mpeg.empty() && !result.cacheHit);
  id=worker.Submit(root,"song.mp3",root+"/default.png");
  assert(worker.Wait(id,std::chrono::seconds(20)) && worker.Take(id,result));
  assert(result.mpeg==firstMpeg);
  // A newer request must invalidate even an already completed result.
  const auto oldCompleted=worker.Submit(root,"song.mp3",root+"/default.png");
  assert(worker.Wait(oldCompleted,std::chrono::seconds(20)));
  id=worker.Submit(root,"missing.mp3");
  assert(!worker.Take(oldCompleted,result));
  assert(worker.Wait(id,std::chrono::seconds(12)) && worker.Take(id,result));
  assert(result.mpeg.empty() && !result.cacheHit);
  assert(unlink((root+"/cover.png").c_str())==0);
  assert(rename((root+"/default.png").c_str(),(root+"/cover.png").c_str())==0);
  std::puts("music replay artwork missing, corrupt, default and stale completion regression passed");
  // Thumbnails are ordinary bounded PNGs, not replay MPEG frames.
  ReplayArtworkWorker previews;
  id=previews.SubmitPreview(root,"song.mp3");
  assert(previews.Wait(id,std::chrono::seconds(12)) && previews.Take(id,result));
  assert(result.mpeg.empty() && PreviewDimensions(result.png,width,height));
  assert(width==512 || height==512);
  const auto firstPreview=result.png;
  id=previews.SubmitPreview(root,"song.mp3");
  assert(previews.Wait(id,std::chrono::seconds(12)) && previews.Take(id,result));
  assert(result.cacheHit && result.png==firstPreview && result.mpeg.empty());
  id=previews.SubmitPreview(root,"missing.mp3");
  assert(previews.Wait(id,std::chrono::seconds(12)) && previews.Take(id,result));
  assert(result.png.empty() && result.mpeg.empty());
  // A separate preview request must not invalidate pending replay artwork.
  const auto replay=worker.Submit(root,"song.mp3");
  id=previews.SubmitPreview(root,"song.mp3");
  assert(worker.Wait(replay,std::chrono::seconds(12)) && worker.Take(replay,result));
  assert(!result.mpeg.empty() && result.png.empty());
  assert(previews.Wait(id,std::chrono::seconds(12)) && previews.Take(id,result));
  assert(result.png==firstPreview && result.mpeg.empty());
  // Native cover browser uses independent bounded BGRA data, not a PNG
  // decoded on the OSD thread. It must not alias the PNG cache.
  id=previews.SubmitPixels(root,"song.mp3");
  assert(previews.Wait(id,std::chrono::seconds(12)) && previews.Take(id,result));
  assert(result.pixels.size()==512u*512u*4u && result.png.empty() && result.mpeg.empty() && !result.cacheHit);
  const auto nativePixels=result.pixels;
  bool opaque=false;
  for(std::size_t n=3;n<nativePixels.size();n+=4) if(nativePixels[n]==255){opaque=true;break;}
  assert(opaque);
  id=previews.SubmitPixels(root,"song.mp3");
  assert(previews.Wait(id,std::chrono::seconds(12)) && previews.Take(id,result));
  assert(result.cacheHit && result.pixels==nativePixels);
  id=previews.SubmitPixels(root,"missing.mp3");
  assert(previews.Wait(id,std::chrono::seconds(12)) && previews.Take(id,result));
  assert(result.pixels.empty());
  id=previews.SubmitPreview(root,"song.mp3");
  assert(previews.Wait(id,std::chrono::seconds(12)) && previews.Take(id,result));
  assert(result.pixels.empty() && result.png==firstPreview);
  // Alternate exact source bytes in the catalog cache; neither a second
  // cover nor the native full-size preview may evict/alias the first.
  {
    ReplayArtworkWorker catalog;
    const auto first=catalog.SubmitCatalogPreview(root,"song.mp3");
    assert(catalog.Wait(first,std::chrono::seconds(12)) && catalog.Take(first,result));
    assert(!result.cacheHit && PreviewDimensions(result.png,width,height));
    assert(width==512 || height==512);
    assert(width<=512 && height<=512);
    const auto firstCatalog=result.png;
    // An unchanged sidecar reuses the already prepared PNG without reading
    // its source bytes. A different track in the same album can share it.
    { std::ofstream track(root+"/second-catalog.mp3"); track.put('x'); }
    auto shared=catalog.SubmitCatalogPreview(root,"second-catalog.mp3");
    assert(catalog.Wait(shared,std::chrono::seconds(12)) && catalog.Take(shared,result));
    assert(result.cacheHit && result.sourceCacheHit && result.png==firstCatalog);
    // A newly introduced higher-priority track sidecar must not be hidden.
    { std::ifstream in(root+"/cover.png",std::ios::binary);
      std::ofstream out(root+"/second-catalog.png",std::ios::binary);
      out<<in.rdbuf(); out.put('x'); }
    shared=catalog.SubmitCatalogPreview(root,"second-catalog.mp3");
    assert(catalog.Wait(shared,std::chrono::seconds(12)) && catalog.Take(shared,result));
    assert(!result.sourceCacheHit && !result.png.empty());
    unlink((root+"/second-catalog.png").c_str());
    unlink((root+"/second-catalog.mp3").c_str());
    std::ifstream original(root+"/cover.png",std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(original)),{});
    original.close();
    { std::ofstream changed(root+"/cover.png",std::ios::binary|std::ios::app); changed.put('x'); }
    const auto second=catalog.SubmitCatalogPreview(root,"song.mp3");
    assert(catalog.Wait(second,std::chrono::seconds(12)) && catalog.Take(second,result));
    assert(!result.sourceCacheHit && !result.png.empty());
    { std::ofstream restored(root+"/cover.png",std::ios::binary|std::ios::trunc); restored.write(bytes.data(),bytes.size()); }
    const auto again=catalog.SubmitCatalogPreview(root,"song.mp3");
    assert(catalog.Wait(again,std::chrono::seconds(12)) && catalog.Take(again,result));
    assert(result.cacheHit && result.png==firstCatalog);
    const auto native=catalog.SubmitPreview(root,"song.mp3");
    assert(catalog.Wait(native,std::chrono::seconds(12)) && catalog.Take(native,result));
    assert(!result.cacheHit && result.png==firstPreview);
    const auto absent=catalog.SubmitCatalogPreview(root,"missing.mp3");
    assert(catalog.Wait(absent,std::chrono::seconds(12)) && catalog.Take(absent,result));
    assert(result.png.empty() && !result.cacheHit);
    catalog.Stop();
  }
  // A new native worker (empty RAM cache) must serve the prepared PNG
  // without invoking FFmpeg; changed source generations must miss.
  {
    std::vector<unsigned char> prepared;
    {
      ReplayArtworkWorker disk;
      disk.ConfigurePreparedCache(root);
      id=disk.SubmitCatalogPreview(root,"song.mp3");
      assert(disk.Wait(id,std::chrono::seconds(12)) && disk.Take(id,result));
      assert(!result.cacheHit && !result.png.empty());
      prepared=result.png;
    }
    {
      ReplayArtworkWorker disk;
      disk.ConfigurePreparedCache(root);
      id=disk.SubmitCatalogPreview(root,"song.mp3");
      assert(disk.Wait(id,std::chrono::seconds(12)) && disk.Take(id,result));
      assert(result.persistentCacheHit && result.sourceCacheHit && result.png==prepared);
      { std::ofstream changed(root+"/cover.png",std::ios::binary|std::ios::app);changed.put('x'); }
      id=disk.SubmitCatalogPreview(root,"song.mp3");
      assert(disk.Wait(id,std::chrono::seconds(12)) && disk.Take(id,result));
      assert(!result.persistentCacheHit && !result.sourceCacheHit && !result.png.empty());
    }
    const std::string cache=root+"/catalog-png-v1";
    DIR *listing=opendir(cache.c_str());assert(listing);
    while(auto *entry=readdir(listing)) {
      const std::string name=entry->d_name;
      if(name!="."&&name!="..")assert(unlink((cache+"/"+name).c_str())==0);
    }
    closedir(listing);assert(rmdir(cache.c_str())==0);
  }
  std::puts("catalog cover persistent restart reuse and source invalidation passed");
  std::puts("catalog cover size, multi-entry exact-byte reuse, native isolation and missing source passed");
  std::puts("native cover browser BGRA conversion, cache isolation and missing cover passed");
  // Published previews use unique paths, bounded retention and private modes.
  std::vector<std::string> published;
  for(int i=0;i<3;++i) {
    id=previews.SubmitPreview(root,"song.mp3","",true);
    assert(previews.Wait(id,std::chrono::seconds(12)) && previews.Take(id,result));
    assert(!result.previewPath.empty());
    struct stat st;
    assert(stat(result.previewPath.c_str(),&st)==0 && (st.st_mode&0777)==0600);
    std::ifstream file(result.previewPath,std::ios::binary);
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)),{});
    assert(bytes==firstPreview);
    published.push_back(result.previewPath);
  }
  assert(published[0]!=published[1] && published[1]!=published[2]);
  assert(access(published[0].c_str(),F_OK)!=0);
  assert(access(published[1].c_str(),F_OK)==0 && access(published[2].c_str(),F_OK)==0);
  const std::string previewDirectory=published[2].substr(0,published[2].find_last_of('/'));
  previews.Stop();
  assert(access(previewDirectory.c_str(),F_OK)!=0);
  std::puts("music artwork private preview file lifecycle passed");
  std::puts("music artwork independent bounded PNG preview and cache passed");
  worker.Stop();
  assert(!worker.Submit(root,"song.mp3"));
  // A test-only wrapper rejects HD filters but delegates SD to the real
  // converter. Production never invokes a shell.
  const char *oldPath=getenv("PATH");
  const std::string savedPath=oldPath?oldPath:"";
  const std::string converter=root+"/ffmpeg";
  {
    std::ofstream script(converter);
    script<<"#!/bin/sh\nfor arg in \"$@\"; do\n"
          <<"  case \"$arg\" in split=2*) exit 1;; esac\n"
          <<"done\nPATH=\"$VDR_MP3_TEST_PATH\"; export PATH\nexec ffmpeg \"$@\"\n";
    assert(script.good());
  }
  assert(chmod(converter.c_str(),0700)==0);
  assert(setenv("VDR_MP3_TEST_PATH",savedPath.c_str(),1)==0);
  assert(setenv("PATH",root.c_str(),1)==0);
  {
    ReplayArtworkWorker fallback;
    id=fallback.Submit(root,"song.mp3");
    assert(fallback.Wait(id,std::chrono::seconds(12)) && fallback.Take(id,result));
    assert(StillDimensions(Payload(result.mpeg),width,height) && width==720 && height==576);
    fallback.Stop();
  }
  assert(unlink(converter.c_str())==0);
  {
    ReplayArtworkWorker missingConverter;
    id=missingConverter.Submit(root,"song.mp3");
    assert(missingConverter.Wait(id,std::chrono::seconds(12)) && missingConverter.Take(id,result));
    assert(result.mpeg.empty());
    missingConverter.Stop();
  }
  assert(setenv("PATH",savedPath.c_str(),1)==0);
  unsetenv("VDR_MP3_TEST_PATH");
  std::puts("music replay artwork SD retry and missing converter fallback passed");
  assert(unlink((root+"/song.mp3").c_str())==0);
  assert(unlink((root+"/cover.png").c_str())==0);
  assert(rmdir(root.c_str())==0);
  std::puts("music replay artwork worker conversion and cancellation passed");
}
