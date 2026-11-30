// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-lyrics-online.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <atomic>
using namespace mp3lyrics;

int main(int argc,char **argv) {
  Signature sig;sig.title="Fixture";sig.artist="Artist";sig.album="Album";sig.durationMs=120000;
  if(argc==2) {
    const std::string scenario=argv[1];
    std::atomic<bool> stop{false};
    std::thread stopper;
    if(scenario=="cancel")stopper=std::thread([&]{std::this_thread::sleep_for(std::chrono::milliseconds(400));stop=true;});
    auto result=LyricsHttps::Fetch(scenario!="disabled",sig,true,[&]{return stop.load();});
    if(stopper.joinable())stopper.join();
    const auto expected=scenario=="found"?ProviderStatus::Found:
      scenario=="missing"?ProviderStatus::Missing:
      scenario=="disabled"?ProviderStatus::Disabled:
      scenario=="cancel"?ProviderStatus::Cancelled:
      scenario=="invalid"||scenario=="wrong-type"?ProviderStatus::Invalid:ProviderStatus::Retry;
    assert(result.status==expected);
    if(scenario=="found")assert(result.lyrics.Active(2300)==1);
    if(scenario=="429"||scenario=="503"){
      std::this_thread::sleep_for(std::chrono::milliseconds(1100));
      assert(LyricsHttps::Fetch(true,sig,true).status==ProviderStatus::Busy);
    }
    std::printf("MUSIC_LRCLIB_TLS %s PASS\n",scenario.c_str());return 0;
  }
  assert(argc==1);
  assert(JsonContentType("application/json; charset=utf-8"));
  assert(!JsonContentType("text/html"));
  LyricsCache cache;
  using Clock=std::chrono::steady_clock;
  auto now=Clock::now();
  unsigned calls=0;
  ProviderStatus response=ProviderStatus::Found;
  auto fetch=[&](bool enabled,const Signature&,bool,const OnlineCancel&){
    assert(enabled);++calls;auto r=OnlineStatus(response);
    if(response==ProviderStatus::Found){r.id=1;r.lyrics=Parse("[00:01]Fixture",true);}
    return r;
  };
  assert(cache.Resolve(false,sig,true,fetch,{},now).status==ProviderStatus::Disabled && calls==0);
  assert(cache.Resolve(true,sig,true,fetch,{},now).status==ProviderStatus::Found && calls==1);
  assert(cache.Resolve(true,sig,true,fetch,{},now).status==ProviderStatus::Found && calls==1);
  assert(cache.Resolve(true,sig,true,fetch,{},now+std::chrono::minutes(31)).status==ProviderStatus::Found && calls==2);
  assert(cache.Resolve(true,sig,false,fetch,{},now).status==ProviderStatus::Found && calls==3);
  assert(cache.Resolve(false,sig,true,fetch,{},now).status==ProviderStatus::Disabled && cache.Size()==0);
  response=ProviderStatus::Missing;
  assert(cache.Resolve(true,sig,true,fetch,{},now).status==ProviderStatus::Missing && calls==4);
  assert(cache.Resolve(true,sig,true,fetch,{},now).status==ProviderStatus::Missing && calls==4);
  response=ProviderStatus::Retry;
  assert(cache.Resolve(true,sig,true,fetch,{},now+std::chrono::minutes(6)).status==ProviderStatus::Retry && calls==5);
  assert(cache.Resolve(true,sig,true,fetch,{},now+std::chrono::minutes(6)).status==ProviderStatus::Retry && calls==6);
  assert(cache.Resolve(true,sig,true,fetch,[]{return true;},now).status==ProviderStatus::Cancelled && calls==6);
  response=ProviderStatus::Found;
  for(unsigned i=0;i<20;++i){sig.title=std::to_string(i);cache.Resolve(true,sig,true,fetch,{},now);}
  assert(cache.Size()==LyricsCache::MaxEntries);
  cache.Clear();assert(cache.Size()==0);
  std::puts("music LRCLIB session cache, TTL, bounded entries and disabled/cancelled policy passed");
}
