// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-library.h"
#include "music-query.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <unistd.h>
using namespace mp3library;
using Clock=std::chrono::steady_clock;

struct Measurement {
  unsigned long long callbacks=0;
  long long micros=0;
};
static int CountInstructions(void *arg) {
  ++static_cast<Measurement*>(arg)->callbacks;
  return 0;
}
template<class Work> Measurement Measure(Catalog &catalog,const char *name,Work work) {
  Measurement m;
  catalog.SetProgressHandler(100,CountInstructions,&m);
  const auto start=Clock::now();
  assert(work());
  m.micros=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count();
  catalog.SetProgressHandler(0,nullptr,nullptr);
  std::printf("CATALOG_PERF %s vm_steps_approx=%llu elapsed_us=%lld\n",name,m.callbacks*100,m.micros);
  return m;
}
int main() {
  char path[]="/tmp/vdr-mp3-perf-XXXXXX";
  int fd=mkstemp(path); assert(fd>=0); close(fd);
  Catalog c;
  assert(c.Open(path));
  auto start=Clock::now();
  std::vector<Track> batch;
  for(int i=0;i<100000;++i) {
    Track t;
    t.source=i<50000?"local":"nas";
    t.path="music/"+std::to_string(i)+".flac";
    t.artist="Artist "+std::to_string(i/100);
    t.albumArtist=t.artist;
    t.album="Album "+std::to_string(i/20);
    t.title="Song "+std::to_string(i);
    t.genre="Genre "+std::to_string(i%20);
    t.disc=1; t.number=i%20+1; t.durationMs=180000;
    if(i==99999) t.title="Straße – rare title";
    batch.push_back(std::move(t));
    if(batch.size()==500) { assert(c.ApplyBatch(batch)); batch.clear(); }
  }
  std::printf("CATALOG_PERF seed rows=100000 elapsed_ms=%lld\n",static_cast<long long>(
    std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start).count()));
  sqlite3_int64 n=0; assert(c.Count(n)&&n==100000);
  std::vector<Track> rows;
  std::vector<Group> groups;
  assert(c.SetFavorite(99999,true));
  assert(c.SetFavorite(100000,true));
  const std::string albumArtist="Artist 999";
  auto first=[&]{return c.List("","","","","",101,0,rows)&&rows.size()==101;};
  auto album=[&]{return c.List("nas","","Album 4999","","",4097,0,rows,&albumArtist,true)&&rows.size()==20&&rows.front().number==1&&rows.back().number==20;};
  auto artist=[&]{return c.List("","Artist 999","","","",101,0,rows)&&rows.size()==100;};
  auto search=[&]{return c.List("","","","","STRASSE",101,0,rows)&&rows.size()==1&&rows[0].id==100000;};
  const auto indexedFirst=Measure(c,"indexed_first_page",first);
  const auto indexedAlbum=Measure(c,"indexed_exact_album",album);
  const auto indexedArtist=Measure(c,"indexed_artist",artist);
  const auto favorites=Measure(c,"favorites",[&]{return c.List("","","","","",101,0,rows,nullptr,false,true)&&rows.size()==2;});
  // A sparse favorite list must not traverse the global 100k track order.
  assert(favorites.callbacks<100);
  Measure(c,"unicode_rare_substring",search);
  Measure(c,"album_groups",[&]{return c.Groups(GroupKind::Album,"nas",101,0,groups)&&groups.size()==101;});
  auto sample=[&]{
    if(!c.Groups(GroupKind::Album,"",9,0,groups,"",true,"",true)||groups.size()!=9)return false;
    for(const auto &g:groups) {
      sqlite3_int64 id=0;
      if(g.count!=20||!c.TrackIdForPath(g.source,g.artworkTrack,id)||id!=g.id)return false;
    }
    return true;
  };
  Measure(c,"v6_random_album_sample",sample);
  Measure(c,"artist_groups",[&]{return c.Groups(GroupKind::Artist,"",101,0,groups)&&groups.size()==101;});
  // Compare the same query semantics against the pre-v6 index set.
  c.Close();
  sqlite3 *db=nullptr; assert(sqlite3_open(path,&db)==SQLITE_OK);
  assert(sqlite3_exec(db,"DROP INDEX tracks_browse_order; DROP INDEX tracks_album_identity; DROP INDEX tracks_artist_exact; DROP INDEX tracks_genre_exact; PRAGMA user_version=5;",nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(db);
  assert(c.OpenReadOnly(path));
  Measure(c,"v5_random_album_sample",sample);
  const auto oldFirst=Measure(c,"v5_first_page",first);
  const auto oldAlbum=Measure(c,"v5_exact_album",album);
  const auto oldArtist=Measure(c,"v5_artist",artist);
  // VM work is deterministic enough for an index regression; wall times
  // are measurements only and never used as an arbitrary CI time gate.
  assert(indexedFirst.callbacks*10<oldFirst.callbacks);
  assert(indexedAlbum.callbacks*10<oldAlbum.callbacks);
  assert(indexedArtist.callbacks*10<oldArtist.callbacks);
  c.Close(); assert(c.Open(path)); c.Close();
  QueryWorker worker;
  Query query; query.search="no such title";
  auto stale=worker.Submit(path,query); assert(stale);
  query=Query(); query.limit=10;
  const auto current=worker.Submit(path,query); assert(current && current!=stale);
  assert(worker.Wait(current,std::chrono::seconds(10)));
  QueryResult result;
  assert(!worker.Take(stale,result));
  assert(worker.Take(current,result)&&result.ok&&result.tracks.size()==10);
  worker.Stop(); unlink(path);
  std::puts("CATALOG_PERF_100K=PASS");
}
