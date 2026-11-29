// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-enrichment.h"
#include <cassert>
#include <cstdio>
#include <unistd.h>
using namespace mp3library;
int main(){
  const std::string a="76df3287-6cda-33eb-8e9a-044b5e15ffdd",b="99b09d02-9cc9-3fed-8431-f162165a9371";
  AlbumMatchData local;
  local.title="Album";local.albumArtist="Artist";local.year=2000;local.discCount=1;local.trackCount=2;
  AlbumMatchTrack track;
  track.disc=1;track.number=1;track.title="One";local.tracks.push_back(track);
  track.number=2;track.title="Two";local.tracks.push_back(track);
  const auto signature=AlbumEvidenceSignature(local);
  assert(!signature.empty());
  std::reverse(local.tracks.begin(),local.tracks.end());
  assert(AlbumEvidenceSignature(local)==signature);
  auto release=local;release.releaseMbid=a;
  auto match=MatchAlbum(local,{release},true);
  assert(match.status==AlbumMatchStatus::Exact);
  local.tracks[0].title="Changed";
  const auto changed=AlbumEvidenceSignature(local);
  assert(changed!=signature);
  const EnrichmentKey key{"/local/source","Artist","Album"},other{"/other/source","Artist","Album"};
  char path[]="/tmp/mp3-enrichment-XXXXXX";
  int fd=mkstemp(path);assert(fd>=0);close(fd);
  AlbumAssignment out;
  {
    EnrichmentStore db;assert(db.Open(path));
    assert(db.Get(key,signature,out)==AssignmentStatus::Missing);
    assert(!db.PutAutomatic(key,signature,AlbumMatchResult(),1));
    assert(db.PutAutomatic(key,signature,match,1));
    assert(db.Get(key,signature,out)==AssignmentStatus::Found && out.releaseMbid==a && out.kind==AssignmentKind::Automatic);
    assert(db.Get(key,changed,out)==AssignmentStatus::Stale);
    assert(db.Get(other,signature,out)==AssignmentStatus::Missing);
    assert(db.PutManual(key,changed,b,2));
    assert(!db.PutAutomatic(key,signature,match,3));
  }
  {
    EnrichmentStore db;assert(db.Open(path));
    assert(db.Get(key,changed,out)==AssignmentStatus::Found&&out.releaseMbid==b&&out.kind==AssignmentKind::Manual);
    assert(db.Get(key,signature,out)==AssignmentStatus::Stale);
    assert(db.PutManual(key,signature,a,4));
    assert(db.Get(key,signature,out)==AssignmentStatus::Found&&out.releaseMbid==a);
    assert(db.Remove(key));assert(db.Get(key,signature,out)==AssignmentStatus::Missing);
  }
  unlink(path);
  char foreign[]="/tmp/mp3-foreign-XXXXXX";
  fd=mkstemp(foreign);assert(fd>=0);close(fd);
  sqlite3 *raw=nullptr;
  assert(sqlite3_open(foreign,&raw)==SQLITE_OK);
  assert(sqlite3_exec(raw,"CREATE TABLE keep_me(x); INSERT INTO keep_me VALUES(42);",nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(raw);
  {EnrichmentStore db;assert(!db.Open(foreign));}
  assert(sqlite3_open(foreign,&raw)==SQLITE_OK);
  sqlite3_stmt *q=nullptr;
  assert(sqlite3_prepare_v2(raw,"SELECT x FROM keep_me",-1,&q,nullptr)==SQLITE_OK);
  assert(sqlite3_step(q)==SQLITE_ROW&&sqlite3_column_int(q,0)==42);
  sqlite3_finalize(q);sqlite3_close(raw);unlink(foreign);
  std::puts("MUSIC_ENRICHMENT=PASS");
}
