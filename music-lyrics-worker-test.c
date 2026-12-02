// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-lyrics-worker.h"
#include <cassert>
#include <cstdio>
#include <fstream>

int main(int argc,char **argv) {
  using namespace mp3lyrics;
  if(argc==3) {
    const auto value=ResolveLocal(argv[1],argv[2],true,[]{return false;});
    assert(value.origin==Origin::Embedded && value.lyrics.kind==Kind::Timed);
    assert(value.lyrics.lines.size()==2 && value.lyrics.Active(2300)==1);
    std::puts("music embedded textual LRC fixture passed");return 0;
  }
#ifdef HAVE_MUSIC_TAGLIB
  if(argc==4 && std::string(argv[3])=="sylt") {
    const std::string root=argv[1],relative=argv[2],path=Join(root,relative);
    // Write only generated CI audio fixtures, never the production reader.
    {
      TagLib::MPEG::File file(path.c_str(),false);
      assert(file.isValid());
      auto *tag=file.ID3v2Tag(true);
      using Frame=TagLib::ID3v2::SynchronizedLyricsFrame;
      auto *frame=new Frame(TagLib::String::UTF8);
      frame->setType(Frame::Lyrics);
      frame->setLanguage("eng");
      frame->setTimestampFormat(Frame::AbsoluteMilliseconds);
      Frame::SynchedTextList entries;
      entries.append(Frame::SynchedText(1000,TagLib::String("First",TagLib::String::UTF8)));
      entries.append(Frame::SynchedText(2300,TagLib::String("Grüße",TagLib::String::UTF8)));
      frame->setSynchedText(entries);tag->addFrame(frame);
      assert(file.save());
    }
    const auto never=[] {return false;};
    auto value=ResolveLocal(root,relative,true,never);
    assert(value.origin==Origin::Embedded && value.lyrics.kind==Kind::Timed);
    assert(value.lyrics.lines.size()==2 && value.lyrics.Active(2300)==1);
    assert(value.lyrics.lines[1].text=="Grüße");
    {
      TagLib::MPEG::File file(path.c_str(),false);
      auto *tag=file.ID3v2Tag(false);assert(tag);
      using Frame=TagLib::ID3v2::SynchronizedLyricsFrame;
      auto *frame=dynamic_cast<Frame*>(tag->frameList("SYLT").front());assert(frame);
      frame->setTimestampFormat(Frame::AbsoluteMpegFrames);
      assert(file.save());
    }
    assert(ResolveLocal(root,relative,true,never).lyrics.kind!=Kind::Timed);
    std::puts("music embedded ID3 SYLT round trip and unsupported timebase passed");return 0;
  }
#endif
  assert(argc==1);
  char tmp[]="/tmp/vdr-mp3-lyrics-XXXXXX";
  assert(mkdtemp(tmp));
  const std::string root=tmp;
  auto write=[&](const std::string &file,const std::string &text){
    std::ofstream out(root+"/"+file,std::ios::binary);out<<text;assert(out.good());
  };
  const auto never=[] {return false;};
  write("track.mp3","synthetic");
  write("track.txt","First\nZweite Zeile");
  auto value=ResolveLocal(root,"track.mp3",true,never);
  assert(value.origin==Origin::Txt && value.lyrics.kind==Kind::Plain && value.lyrics.lines.size()==2);
  write("track.lrc","[00:02.30]Grüße\n");
  value=ResolveLocal(root,"track.mp3",true,never);
  assert(value.origin==Origin::Lrc && value.lyrics.Active(2300)==0);
  assert(ResolveLocal(root,"../track.mp3",true,never).lyrics.kind==Kind::Missing);
  assert(ResolveLocal(root,"track.mp3",true,[]{return true;}).lyrics.kind==Kind::Missing);
  assert(unlink((root+"/track.lrc").c_str())==0);
  assert(symlink("track.txt",(root+"/track.lrc").c_str())==0);
  assert(ResolveLocal(root,"track.mp3",true,never).origin==Origin::Txt);
  assert(unlink((root+"/track.lrc").c_str())==0);
  write("track.lrc",std::string(MaxBytes+1,'x'));
  assert(ResolveLocal(root,"track.mp3",true,never).origin==Origin::Txt);
  assert(unlink((root+"/track.lrc").c_str())==0);
  assert(mkfifo((root+"/track.lrc").c_str(),0600)==0);
  assert(ResolveLocal(root,"track.mp3",true,never).origin==Origin::Txt);
  assert(unlink((root+"/track.lrc").c_str())==0);
  Worker local;
  auto id=local.Submit(root,"track.mp3");
  assert(id && local.Wait(id,std::chrono::seconds(3)));
  auto snap=local.Get();
  assert(snap.id==id && snap.result && snap.result->origin==Origin::Txt);
  local.Cancel();assert(!local.Get().id);
  local.Stop();assert(!local.Submit(root,"track.mp3"));
#ifdef HAVE_MUSIC_ONLINE_METADATA
  Signature signature;signature.title="Fixture";signature.artist="Artist";signature.album="Album";signature.durationMs=120000;
  std::atomic<unsigned> remoteCalls{0};
  Session online(ResolveLocal,[&](bool enabled,const Signature &s,bool,const OnlineCancel &){
    assert(enabled && s.title=="Fixture");++remoteCalls;
    ProviderResult result;result.status=ProviderStatus::Found;result.id=1;result.lyrics=Parse("[00:01]Fixture",true);return result;
  });
  auto await=[&]{for(int n=0;n<300;++n){auto s=online.Get();if(s.id && !s.pending && s.result)return s.result;std::this_thread::sleep_for(std::chrono::milliseconds(10));}assert(false);return std::shared_ptr<const Result>();};
  online.Track(root,"track.mp3",signature);
  online.ConfigureOnline(true);assert(!online.Get().id && remoteCalls==0);
  online.View(true);assert(await()->origin==Origin::Txt && remoteCalls==0);
  online.View(false);
  assert(unlink((root+"/track.txt").c_str())==0);
  online.ConfigureOnline(false);online.View(true);assert(await()->origin==Origin::None && remoteCalls==0);
  online.ConfigureOnline(true);assert(await()->origin==Origin::Online && remoteCalls==1);
  online.View(false);online.View(true);assert(await()->origin==Origin::Online && remoteCalls==1);
  online.ConfigureOnline(false);assert(await()->origin==Origin::None && remoteCalls==1);
  online.ConfigureOnline(true);assert(await()->origin==Origin::Online && remoteCalls==2);
  online.View(false);online.Stop();
  std::mutex remoteMutex;
  std::condition_variable remoteGate;
  bool enteredRemote=false, releaseRemote=false;
  Session interrupted(ResolveLocal,[&](bool,const Signature&,bool,const OnlineCancel &cancel){
    std::unique_lock<std::mutex> lock(remoteMutex);
    enteredRemote=true;remoteGate.notify_all();
    assert(remoteGate.wait_for(lock,std::chrono::seconds(3),[&]{return releaseRemote;}));
    assert(cancel());
    ProviderResult r;r.status=ProviderStatus::Found;r.id=3;r.lyrics=Parse("[00:01]Stale",true);return r;
  });
  interrupted.ConfigureOnline(true);
  interrupted.Track(root,"track.mp3",signature);interrupted.View(true);
  {
    std::unique_lock<std::mutex> lock(remoteMutex);
    assert(remoteGate.wait_for(lock,std::chrono::seconds(3),[&]{return enteredRemote;}));
  }
  interrupted.ConfigureOnline(false);
  {
    std::lock_guard<std::mutex> lock(remoteMutex);
    releaseRemote=true;remoteGate.notify_all();
  }
  for(int n=0;n<300 && interrupted.Get().pending;++n)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  auto finalSnapshot=interrupted.Get();
  assert(!finalSnapshot.pending && finalSnapshot.result && finalSnapshot.result->origin==Origin::None);
  interrupted.Stop();
  write("track.txt","First\nZweite Zeile");
  std::puts("music integrated lyrics local priority, opt-in, hidden view and cache reset passed");
#endif
  assert(unlink((root+"/track.txt").c_str())==0);
  assert(unlink((root+"/track.mp3").c_str())==0);
  assert(rmdir(root.c_str())==0);

  std::mutex gate;
  std::condition_variable entered;
  bool running=false,release=false;
  Worker worker([&](const std::string&,const std::string &name,bool,const Cancelled &cancelled){
    if(name=="old") {
      std::unique_lock<std::mutex> lock(gate);
      running=true;entered.notify_all();
      entered.wait(lock,[&]{return release;});
      assert(cancelled());
    }
    Result r;r.lyrics=Parse(name,false);return r;
  });
  const auto old=worker.Submit("/","old");
  {
    std::unique_lock<std::mutex> lock(gate);
    assert(entered.wait_for(lock,std::chrono::seconds(3),[&]{return running;}));
  }
  const auto fresh=worker.Submit("/","fresh");
  assert(fresh!=old && worker.Get().pending && !worker.Get().result);
  {
    std::lock_guard<std::mutex> lock(gate);release=true;entered.notify_all();
  }
  assert(!worker.Wait(old,std::chrono::seconds(3)));
  assert(worker.Wait(fresh,std::chrono::seconds(3)));
  snap=worker.Get();
  assert(snap.id==fresh && snap.result && snap.result->lyrics.lines[0].text=="fresh");
  worker.Cancel();assert(!worker.Get().result);
  worker.Stop();
  std::atomic<int> calls{0};
  Session session([&](const std::string&,const std::string &name,bool,const Cancelled &){
    ++calls;Result r;r.lyrics=Parse(name,false);return r;
  });
  session.Track("/","hidden");
  assert(!session.Get().id && calls==0);
  session.View(true);
  assert(session.Get().id);
  session.View(false);
  assert(!session.Get().id && !session.Get().result);
  session.Track("/","next");
  assert(!session.Get().id);
  session.View(true);
  assert(session.Get().id);
  session.Stop();
  std::atomic<int> hints{0};
  Session remote([](const std::string&,const std::string &name,bool,const Cancelled &) {
    Result r;r.lyrics=Parse(name,false);return r;
  });
  remote.SetCompletionHint([&]{++hints;});
  remote.Track("/","remote"
#ifdef HAVE_MUSIC_ONLINE_METADATA
    ,Signature{}
#endif
    ,42);
  assert(!remote.Get().id && !remote.RequestCurrent(41,true).id);
  const auto demand=remote.RequestCurrent(42,true);assert(demand.id);
  for(int n=0;n<300 && (remote.Get().pending || !hints);++n)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  assert(hints==1 && remote.RequestCurrent(42,true).result && remote.Get().id==demand.id);
  remote.View(true);remote.View(false);
  assert(remote.Get().id==demand.id);
  remote.Track("/","next"
#ifdef HAVE_MUSIC_ONLINE_METADATA
    ,Signature{}
#endif
    ,43);
  assert(!remote.RequestCurrent(42,true).id && !remote.Get().id);
  remote.Stop();
  std::puts("music local lyrics resolution, file bounds, on-demand session and stale worker results passed");
}
