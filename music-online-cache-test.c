// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-online-cache.h"
#include <cassert>
#include <cstdio>

int main() {
  using namespace mp3library;
  const std::string a="76df3287-6cda-33eb-8e9a-044b5e15ffdd",b="99b09d02-9cc9-3fed-8431-f162165a9371",c="99b09d02-9cc9-3fed-8431-f162165a9372";
  char tmp[]="/tmp/vdr-mp3-online-cache-XXXXXX";
  int fd=mkstemp(tmp); assert(fd>=0); close(fd);
  const unsigned char png[]={137,80,78,71,13,10,26,10,0,0,0,0};
  Artwork art,out;
  assert(StoreArtwork(art,ArtworkOrigin::OnlineCover,png,sizeof(png)));
  {
    OnlineCoverCache cache(24,2);
    assert(cache.Open(tmp));
    assert(cache.Get(a,out,100)==OnlineCoverStatus::Miss);
    assert(cache.Put(a,OnlineCoverStatus::Found,art,100));
    assert(cache.Put(b,OnlineCoverStatus::NotFound,Artwork(),101));
    assert(!cache.Put(c,OnlineCoverStatus::Retry,art,102));
    assert(!cache.Put(c,OnlineCoverStatus::Cancelled,art,102));
    assert(!cache.Put("invalid",OnlineCoverStatus::Found,art,102));
    assert(cache.Get(a,out,103)==OnlineCoverStatus::Found && out.bytes==art.bytes);
    assert(cache.Get(b,out,102)==OnlineCoverStatus::NotFound && out.bytes.empty());
    assert(cache.Put(c,OnlineCoverStatus::Found,art,104)); // evict b, least recently used
    assert(cache.Get(b,out,105)==OnlineCoverStatus::Miss);
  }
  {
    OnlineCoverCache cache(24,2); assert(cache.Open(tmp));
    assert(cache.Get(a,out,106)==OnlineCoverStatus::Found && out.origin==ArtworkOrigin::OnlineCover);
    assert(cache.Get(c,out,106)==OnlineCoverStatus::Found);
    assert(cache.Get(a,out,100+OnlineCoverPositiveTtl)==OnlineCoverStatus::Miss);
    assert(cache.Put(b,OnlineCoverStatus::NotFound,Artwork(),200+OnlineCoverPositiveTtl));
    assert(cache.Get(b,out,200+OnlineCoverPositiveTtl+OnlineCoverNegativeTtl-1)==OnlineCoverStatus::NotFound);
    assert(cache.Get(b,out,200+OnlineCoverPositiveTtl+OnlineCoverNegativeTtl)==OnlineCoverStatus::Miss);
    Artwork bad; bad.bytes.assign(25,0xff);
    assert(!cache.Put(a,OnlineCoverStatus::Found,bad,300));
  }
  {
    OnlineCoverCache cache;assert(cache.Open(tmp));
    assert(cache.Put(a,OnlineCoverStatus::Found,art,100));
    assert(cache.Put(b,OnlineCoverStatus::NotFound,Artwork(),101));
    assert(OnlineCoverCache::ClearExisting(tmp));
    assert(cache.Get(a,out,102)==OnlineCoverStatus::Miss);
    assert(cache.Get(b,out,102)==OnlineCoverStatus::Miss);
  }
  assert(unlink(tmp)==0);
  assert(!OnlineCoverCache::ClearExisting(tmp)&&access(tmp,F_OK)!=0);
  char foreign[]="/tmp/vdr-mp3-foreign-db-XXXXXX";
  fd=mkstemp(foreign); assert(fd>=0); close(fd);
  sqlite3 *db=nullptr; assert(sqlite3_open(foreign,&db)==SQLITE_OK);
  assert(sqlite3_exec(db,"CREATE TABLE tracks(id INTEGER)",nullptr,nullptr,nullptr)==SQLITE_OK);
  assert(sqlite3_close(db)==SQLITE_OK);
  { OnlineCoverCache cache; assert(!cache.Open(foreign)); }
  assert(!OnlineCoverCache::ClearExisting(foreign));
  assert(sqlite3_open(foreign,&db)==SQLITE_OK);
  sqlite3_stmt *q=nullptr;
  assert(sqlite3_prepare_v2(db,"SELECT id FROM tracks",-1,&q,nullptr)==SQLITE_OK);
  sqlite3_finalize(q);sqlite3_close(db);
  assert(unlink(foreign)==0);
  std::puts("MUSIC_ONLINE_CACHE_CLEAR=PASS");
  std::puts("MUSIC_ONLINE_CACHE=PASS");
}
