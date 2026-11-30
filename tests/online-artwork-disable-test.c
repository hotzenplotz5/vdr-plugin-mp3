// SPDX-License-Identifier: GPL-2.0-or-later
#include "../music-replay-artwork.h"
#include <cassert>
#include <cstdio>
#include <fstream>
using namespace mp3library;

int main(int argc,char **argv){
  assert(argc==3);
  char tmp[]="/tmp/mp3-online-artwork-disable-XXXXXX";
  assert(mkdtemp(tmp));
  const std::string root=tmp,track=root+"/song.flac",cover=root+"/song.png";
  const std::string dbPath=root+"/cover.db",marker=root+"/entered",fifo=root+"/hold",converter=root+"/ffmpeg";
  auto copy=[](const std::string &from,const std::string &to){
    std::ifstream in(from,std::ios::binary);assert(in.good());
    std::ofstream out(to,std::ios::binary);out<<in.rdbuf();out.close();assert(out.good());
  };
  copy(argv[1],track);
  const auto mbid=ReadMusicReleaseMbid(track);
  assert(mbid=="76df3287-6cda-33eb-8e9a-044b5e15ffdd");
  Artwork art;
  assert(ReadArtworkFile(argv[2],ArtworkOrigin::OnlineCover,art));
  {
    OnlineCoverCache cache;assert(cache.Open(dbPath));
    assert(cache.Put(mbid,OnlineCoverStatus::Found,art,std::time(nullptr)));
  }
  const char *oldPath=getenv("PATH");
  const std::string savedPath=oldPath?oldPath:"";
  assert(mkfifo(fifo.c_str(),0600)==0);
  const int hold=open(fifo.c_str(),O_RDWR|O_NONBLOCK|O_CLOEXEC);
  assert(hold>=0);
  {
    std::ofstream wrapper(converter);
    wrapper<<"#!/bin/sh\n: > \"$MP3_ART_TEST_ENTERED\"\n"
      <<"IFS= read -r token < \"$MP3_ART_TEST_FIFO\" || exit 1\n"
      <<"test \"$token\" = R || exit 1\nPATH=\"$MP3_ART_TEST_PATH\"; export PATH\nexec ffmpeg \"$@\"\n";
    assert(wrapper.good());
  }
  assert(chmod(converter.c_str(),0700)==0);
  assert(setenv("MP3_ART_TEST_ENTERED",marker.c_str(),1)==0);
  assert(setenv("MP3_ART_TEST_FIFO",fifo.c_str(),1)==0);
  assert(setenv("MP3_ART_TEST_PATH",savedPath.c_str(),1)==0);
  assert(setenv("PATH",root.c_str(),1)==0);
  auto entered=[&]{
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    while(access(marker.c_str(),F_OK)!=0&&std::chrono::steady_clock::now()<until)
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(access(marker.c_str(),F_OK)==0);
  };
  ReplayArtworkResult result;
  {
    ReplayArtworkWorker worker;
    worker.ConfigureOnlineCache(dbPath);
    const auto id=worker.SubmitPreview(root,"song.flac","",true);
    assert(id);entered();
    // No token is sent: invalidating the request must terminate the held
    // converter cooperatively, not wait for its ordinary 5s deadline.
    worker.ConfigureOnlineCache("");
    assert(worker.Wait(id,std::chrono::seconds(3))&&worker.Take(id,result));
    assert(result.png.empty()&&result.mpeg.empty()&&result.previewPath.empty()&&!result.cacheHit);
    worker.Stop();
  }
  assert(unlink(marker.c_str())==0);
  {
    ReplayArtworkWorker worker;
    worker.ConfigureOnlineCache(dbPath);
    const auto id=worker.SubmitPreview(root,"song.flac","",true);
    assert(id);entered();
    assert(write(hold,"R\n",2)==2);
    assert(worker.Wait(id,std::chrono::seconds(12)));
    // Completed, but not consumed: disabling must revoke that result too.
    worker.ConfigureOnlineCache("");
    assert(worker.Take(id,result)&&result.png.empty()&&result.previewPath.empty()&&!result.cacheHit);
    worker.ConfigureOnlineCache(dbPath);
    const auto next=worker.SubmitPreview(root,"song.flac","",true);
    assert(worker.Wait(next,std::chrono::seconds(12))&&worker.Take(next,result));
    assert(!result.png.empty()&&!result.previewPath.empty());
    worker.Stop();
  }
  assert(unlink(marker.c_str())==0);
  // A local conversion must not be cancelled by the online configuration.
  copy(argv[2],cover);
  {
    ReplayArtworkWorker worker;
    worker.ConfigureOnlineCache(dbPath);
    const auto id=worker.SubmitPreview(root,"song.flac","",true);
    assert(id);entered();worker.ConfigureOnlineCache("");
    assert(write(hold,"R\n",2)==2);
    assert(worker.Wait(id,std::chrono::seconds(12))&&worker.Take(id,result));
    assert(!result.png.empty()&&!result.previewPath.empty());
    worker.Stop();
  }
  close(hold);
  assert(setenv("PATH",savedPath.c_str(),1)==0);
  unsetenv("MP3_ART_TEST_ENTERED");unsetenv("MP3_ART_TEST_FIFO");unsetenv("MP3_ART_TEST_PATH");
  for(const auto &p:{marker,fifo,converter,track,cover,dbPath})assert(unlink(p.c_str())==0);
  assert(rmdir(root.c_str())==0);
  std::puts("MUSIC_ONLINE_ARTWORK_DISABLE_CONVERSION=PASS");
}
