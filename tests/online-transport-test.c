// SPDX-License-Identifier: GPL-2.0-or-later
// Real libcurl transport, with network restricted to the test-only TLS peer.
#include "../music-brainz.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <atomic>
using namespace mp3library;

int main(int argc,char **argv) {
  assert(argc==4);
  const std::string scenario=argv[1],provider=argv[2],path=argv[3];
  const std::string id="76df3287-6cda-33eb-8e9a-044b5e15ffdd";
  BrainzRelease release;
  Artwork art;
  if(scenario=="cache-read"||scenario=="cache-write"||scenario=="negative-write"||scenario=="negative-read"){
    OnlineCoverCache cache;assert(cache.Open(path));
    const bool positive=scenario=="cache-read"||scenario=="cache-write";
    const bool read=scenario=="cache-read"||scenario=="negative-read";
    unsigned calls=0;
    auto fetch=[&](const std::string &mbid,Artwork &out,const OnlineCancel &stop){
      ++calls;assert(!read);return CoverHttps::Fetch(mbid,out,stop);
    };
    assert(ResolveOnlineCover(true,cache,id,art,100,fetch)==
           (positive?OnlineCoverStatus::Found:OnlineCoverStatus::NotFound));
    assert(calls==(read?0u:1u));
    assert(positive==!art.bytes.empty());
    assert(ResolveOnlineCover(true,cache,id,art,101,fetch)==
           (positive?OnlineCoverStatus::Found:OnlineCoverStatus::NotFound));
    assert(calls==(read?0u:1u));
  }else{
    std::atomic<bool> cancelled{false};
    std::thread stopper;
    if(scenario=="cancel")stopper=std::thread([&]{
      std::this_thread::sleep_for(std::chrono::milliseconds(500));cancelled.store(true);
    });
    const auto start=std::chrono::steady_clock::now();
    if(provider=="brainz"){
      const auto status=BrainzHttps::Lookup(true,id,release,[&]{return cancelled.load();});
      const auto expected=scenario=="404"?BrainzStatus::Missing:
        scenario=="invalid"?BrainzStatus::Invalid:
        scenario=="cancel"?BrainzStatus::Cancelled:BrainzStatus::Retry;
      assert(status==expected);
      assert(release.album.releaseMbid.empty());
    }else{
      assert(provider=="cover");
      const auto status=CoverHttps::Fetch(id,art,[&]{return cancelled.load();});
      const auto expected=scenario=="404"?OnlineCoverStatus::NotFound:
        scenario=="cancel"?OnlineCoverStatus::Cancelled:OnlineCoverStatus::Retry;
      assert(status==expected&&art.bytes.empty());
    }
    const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now()-start).count();
    if(stopper.joinable())stopper.join();
    if(scenario=="timeout")assert(ms>=7000&&ms<15000);
    if(scenario=="cancel")assert(ms<7000);
    if(scenario=="429"||scenario=="503"){
      // Beyond the ordinary one-second slot, but inside the 60s backoff.
      // The OTHER provider must also be blocked without any second HTTP call.
      std::this_thread::sleep_for(std::chrono::milliseconds(1100));
      if(provider=="brainz")assert(CoverHttps::Fetch(id,art)==OnlineCoverStatus::Retry);
      else assert(BrainzHttps::Lookup(true,id,release)==BrainzStatus::Busy);
    }
    std::printf("transport %s %s duration_ms=%lld\n",provider.c_str(),scenario.c_str(),static_cast<long long>(ms));
  }
  std::printf("MUSIC_TLS_CASE %s %s PASS\n",provider.c_str(),scenario.c_str());
}
