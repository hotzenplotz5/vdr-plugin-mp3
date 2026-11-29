// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-enrichment.h"
#include <cassert>
#include <cstdio>
#include <unistd.h>
using namespace mp3library;
int main(){
  char path[]="/tmp/mp3-release-meta-XXXXXX";
  int fd=mkstemp(path);assert(fd>=0);close(fd);
  const std::string id="76df3287-6cda-33eb-8e9a-044b5e15ffdd",group="99b09d02-9cc9-3fed-8431-f162165a9371";
  const EnrichmentKey key{"source","Artist","Album"};
  sqlite3 *db=nullptr;
  assert(sqlite3_open(path,&db)==SQLITE_OK);
  assert(sqlite3_exec(db,"PRAGMA application_id=1297101637; PRAGMA user_version=1;"
    "CREATE TABLE album_assignment_v1(source TEXT NOT NULL,artist TEXT NOT NULL,album TEXT NOT NULL,"
    "evidence TEXT NOT NULL,mbid TEXT NOT NULL,kind INTEGER NOT NULL,score INTEGER NOT NULL,updated INTEGER NOT NULL,"
    "PRIMARY KEY(source,artist,album)) WITHOUT ROWID;"
    "INSERT INTO album_assignment_v1 VALUES('source','Artist','Album','evidence','76df3287-6cda-33eb-8e9a-044b5e15ffdd',2,0,1);",
    nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(db);
  AlbumAssignment a;ReleaseMetadata m;
  {
    EnrichmentStore store;assert(store.OpenReadOnly(path));
    assert(store.Get(key,"evidence",a)==AssignmentStatus::Found&&a.kind==AssignmentKind::Manual);
    assert(!store.GetReleaseMetadata(id,m));
  }
  {
    EnrichmentStore store;assert(store.Open(path));
    assert(store.Get(key,"evidence",a)==AssignmentStatus::Found&&a.kind==AssignmentKind::Manual);
    m.releaseMbid=id;m.releaseGroupMbid=group;m.title="Online Album";m.artist="Online Artist";
    m.releaseDate="2000";m.firstReleaseDate="1998";m.country="DE";m.primaryType="Album";
    m.labels="Test";m.artistMbids=group;m.discCount=2;m.trackCount=20;m.fetched=100;
    assert(store.PutReleaseMetadata(m));
    m.title="Older";m.fetched=99;assert(store.PutReleaseMetadata(m));
    m.releaseGroupMbid="bad";assert(!store.PutReleaseMetadata(m));
  }
  {
    EnrichmentStore store;assert(store.OpenReadOnly(path));
    assert(store.GetReleaseMetadata(id,m)&&m.releaseMbid==id&&m.releaseGroupMbid==group&&m.title=="Online Album");
    assert(m.releaseDate=="2000"&&m.firstReleaseDate=="1998"&&m.fetched==100&&m.discCount==2&&m.trackCount==20);
    assert(!store.GetReleaseMetadata(group,m));
    assert(store.Get(key,"evidence",a)==AssignmentStatus::Found&&a.releaseMbid==id&&a.kind==AssignmentKind::Manual);
  }
  assert(unlink(path)==0);
  std::puts("MUSIC_RELEASE_METADATA=PASS");
}
