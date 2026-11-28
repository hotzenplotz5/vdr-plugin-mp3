// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-library.h"
#include <cassert>
#include <cstdio>
#include <unistd.h>

int main() {
  char path[]="/tmp/vdr-mp3-library-test-XXXXXX";
  int fd=mkstemp(path); assert(fd>=0); close(fd);
  mp3library::Catalog c;
  assert(c.Open(path));
  mp3library::Track t;
  t.source="nas"; t.path="A/01.flac"; t.title="Grüße = 'Test'";
  t.artist="Künstler"; t.album="Album"; t.albumArtist="Various Artists";
  t.genre="Jazz"; t.number=1; t.disc=2; t.durationMs=240000; t.size=12345678901LL;
  assert(c.Upsert(t));
  c.Close();
  sqlite3 *db=nullptr; assert(sqlite3_open(path,&db)==SQLITE_OK);
  sqlite3_stmt *s=nullptr;
  assert(sqlite3_prepare_v2(db,"SELECT title,artist FROM tracks",-1,&s,nullptr)==SQLITE_OK);
  assert(sqlite3_step(s)==SQLITE_ROW);
  assert(std::string((const char*)sqlite3_column_text(s,0))==t.title);
  assert(std::string((const char*)sqlite3_column_text(s,1))==t.artist);
  sqlite3_finalize(s); sqlite3_close(db);
  assert(c.Open(path));
  t.title="Updated"; assert(c.Upsert(t));
  sqlite3_int64 n=0; assert(c.Count(n) && n==1);
  t.source="local"; assert(c.Upsert(t)); assert(c.Count(n) && n==2);
  c.Close(); assert(c.Open(path)); assert(c.Count(n) && n==2); c.Close();
  assert(sqlite3_open(path,&db)==SQLITE_OK);
  s=nullptr;
  assert(sqlite3_prepare_v2(db,"SELECT id,title,size FROM tracks WHERE source='nas'",-1,&s,nullptr)==SQLITE_OK);
  assert(sqlite3_step(s)==SQLITE_ROW && sqlite3_column_int64(s,0)==1);
  assert(std::string((const char*)sqlite3_column_text(s,1))=="Updated");
  assert(sqlite3_column_int64(s,2)==12345678901LL); sqlite3_finalize(s);
  assert(sqlite3_exec(db,"PRAGMA user_version=99",nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(db); assert(!c.Open(path)); unlink(path);
  char foreign[]="/tmp/vdr-mp3-foreign-test-XXXXXX";
  fd=mkstemp(foreign); assert(fd>=0); close(fd);
  assert(sqlite3_open(foreign,&db)==SQLITE_OK);
  assert(sqlite3_exec(db,"CREATE TABLE unrelated(value TEXT)",nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(db); assert(!c.Open(foreign)); unlink(foreign);
  assert(c.Open(":memory:")); assert(!c.Upsert(mp3library::Track())); c.Close();
  std::puts("music library smoke test passed");
}
