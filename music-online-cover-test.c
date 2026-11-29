// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-online-cover.h"
#include <cassert>
#include <cstdio>

int main() {
  using namespace mp3library;
  assert(curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK);
  assert(CoverProviderUrl("https://coverartarchive.org/release/x/front-500"));
  assert(CoverProviderUrl("https://ia801234.us.archive.org/a.jpg"));
  assert(!CoverProviderUrl("http://archive.org/a"));
  assert(!CoverProviderUrl("https://archive.org.evil.example/a"));
  assert(!CoverProviderUrl("https://user:pass@archive.org/a"));
  assert(!CoverProviderUrl("https://archive.org:8443/a"));
  assert(!CoverProviderUrl("https://127.0.0.1/a"));
  const std::string a="76df3287-6cda-33eb-8e9a-044b5e15ffdd",b="99b09d02-9cc9-3fed-8431-f162165a9371";
  const std::vector<unsigned char> image={0xff,0xd8,0xff,0xe0,0,0};
  Artwork out;
  assert(CoverHttpResult(200,image,out)==OnlineCoverStatus::Found);
  assert(CoverHttpResult(200,{1,2,3},out)==OnlineCoverStatus::Retry);
  assert(CoverHttpResult(404,{},out)==OnlineCoverStatus::NotFound);
  assert(CoverHttpResult(503,{},out)==OnlineCoverStatus::Retry);
  assert(CoverHttpResult(429,{},out)==OnlineCoverStatus::Retry);
  {
    CoverRateSlot first; assert(first.Admit());
    CoverRateSlot second; assert(!second.Admit());
  }
  { CoverRateSlot immediate; assert(!immediate.Admit()); }
  assert(CoverHttps::Fetch(a,out,[]{return true;})==OnlineCoverStatus::Cancelled);
  assert(CoverHttps::Fetch("invalid",out)==OnlineCoverStatus::Retry);
  OnlineCoverCache cache;
  assert(cache.Open(":memory:"));
  unsigned calls=0;
  auto fetch=[&](const std::string &id,Artwork &art,const OnlineCancel &) {
    ++calls;
    return CoverHttpResult(id==a?200:404,image,art);
  };
  assert(ResolveOnlineCover(false,cache,a,out,100,fetch)==OnlineCoverStatus::Miss && calls==0);
  assert(ResolveOnlineCover(true,cache,a,out,100,fetch)==OnlineCoverStatus::Found && calls==1);
  assert(ResolveOnlineCover(true,cache,a,out,101,fetch)==OnlineCoverStatus::Found && calls==1 && out.bytes==image);
  assert(ResolveOnlineCover(true,cache,b,out,102,fetch)==OnlineCoverStatus::NotFound && calls==2);
  assert(ResolveOnlineCover(true,cache,b,out,103,fetch)==OnlineCoverStatus::NotFound && calls==2);
  assert(ResolveOnlineCover(true,cache,b,out,104,fetch,[]{return true;})==OnlineCoverStatus::Cancelled && calls==2);
  unsigned transient=0;
  auto retry=[&](const std::string&,Artwork&,const OnlineCancel&){++transient; return OnlineCoverStatus::Retry;};
  assert(ResolveOnlineCover(true,cache,b,out,102+OnlineCoverNegativeTtl,retry)==OnlineCoverStatus::Retry);
  assert(ResolveOnlineCover(true,cache,b,out,103+OnlineCoverNegativeTtl,retry)==OnlineCoverStatus::Retry && transient==2);
  curl_global_cleanup();
  std::puts("MUSIC_ONLINE_COVER_POLICY=PASS");
}
