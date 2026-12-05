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
  t.replayGain.trackGain=mp3library::GainNumber(-6.0,false);
  t.replayGain.trackPeak=mp3library::GainNumber(0.8,true);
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
  t.source="local"; t.path="A/02.flac"; assert(c.Upsert(t)); assert(c.Count(n) && n==2);
  std::vector<mp3library::Track> rows;
  assert(c.List("nas","","","","updated",10,0,rows) && rows.size()==1 && rows[0].id==1);
  assert(rows[0].replayGain.trackGain.valid && rows[0].replayGain.trackGain.value==-6.0);
  assert(rows[0].replayGain.trackPeak.valid && rows[0].replayGain.trackPeak.value==0.8);
  assert(!rows[0].replayGain.albumGain.valid);
  using mp3library::GainMode;
  using mp3library::ParseGain;
  using mp3library::ReplayMultiplier;
  assert(ParseGain(" +0.00 dB ",false).valid);
  assert(!ParseGain("NaN",false).valid && !ParseGain("Inf",true).valid);
  assert(!ParseGain("1,5 dB",false).valid && !ParseGain("0",true).valid);
  assert(!ParseGain("3 dB junk",false).valid && !ParseGain("1000",false).valid);
  mp3library::ReplayGain rg;
  rg.trackGain=ParseGain("-6.020599913 dB",false);
  assert(std::abs(ReplayMultiplier(rg,GainMode::Track)-0.5)<1e-8);
  assert(ReplayMultiplier(rg,GainMode::Album)==ReplayMultiplier(rg,GainMode::Track));
  rg.albumGain=ParseGain("+6 dB",false);
  rg.albumPeak=ParseGain("1.25",true);
  assert(std::abs(ReplayMultiplier(rg,GainMode::Album)-0.999/1.25)<1e-8);
  assert(ReplayMultiplier(rg,GainMode::Off)==1.0);
  rg.albumPeak=mp3library::GainValue();
  assert(ReplayMultiplier(rg,GainMode::Album)==1.0);
  assert(c.SupportsFavorites() && !rows[0].favorite);
  assert(c.SetFavorite(1,true) && c.SetFavorite(1,true));
  mp3library::Track refreshed=t; refreshed.source="nas"; refreshed.path="A/01.flac"; refreshed.title="Updated";
  assert(c.Upsert(refreshed)); // rescan never resets user favorites
  assert(!c.SetFavorite(999999,true));
  assert(c.List("","","","","",10,0,rows,nullptr,false,true) && rows.size()==1 && rows[0].id==1 && rows[0].favorite);
  assert(c.List("local","","","","",10,0,rows,nullptr,false,true) && rows.empty());
  assert(c.List("","Künstler","Album","Jazz","",1,0,rows) && rows.size()==1);
  sqlite3_int64 first=rows[0].id;
  assert(c.List("","Künstler","Album","Jazz","",1,1,rows) && rows.size()==1 && rows[0].id!=first);
  assert(c.List("","","","","%",10,0,rows) && rows.empty());
  assert(c.List("","","","","jazz",10,0,rows) && rows.size()==2);
#ifdef HAVE_MUSIC_UTF8PROC
  assert(c.List("","","","","KÜNSTLER",10,0,rows) && rows.size()==2);
  assert(c.List("","","","","KU\u0308NSTLER",10,0,rows) && rows.size()==2);
  assert(mp3library::FoldSearch("Straße")=="strasse");
  // Exhaustively compare the ASCII fast path with the Unicode reference,
  // including embedded NUL and control bytes, using explicit lengths.
  std::string ascii;
  for(int i=0;i<128;++i) ascii.push_back(static_cast<char>(i));
  utf8proc_uint8_t *reference=nullptr;
  const auto len=utf8proc_map(reinterpret_cast<const utf8proc_uint8_t *>(ascii.data()),
    static_cast<utf8proc_ssize_t>(ascii.size()),&reference,
    static_cast<utf8proc_option_t>(UTF8PROC_STABLE|UTF8PROC_COMPOSE|UTF8PROC_CASEFOLD));
  assert(len>=0);
  assert(mp3library::FoldSearch(ascii)==std::string(reinterpret_cast<const char *>(reference),static_cast<std::size_t>(len)));
  std::free(reference);
  assert(mp3library::FoldSearch("GRÜSSE Straße")=="grüsse strasse");
  std::puts("ASCII fast path matches Unicode reference");
#else
  assert(c.List("","","","","KÜNSTLER",10,0,rows) && rows.empty());
#endif
  assert(c.List("","","","","' OR 1=1",10,0,rows) && rows.empty());
  assert(!c.List("","","","","",513,0,rows));
  mp3library::Track extra=t; extra.path="B/02.flac"; extra.title="100% Jazz";
  mp3library::Track invalid;
  assert(!c.ApplyBatch({extra,invalid}));
  assert(c.Count(n) && n==2);
  assert(c.ApplyBatch({extra}));
  assert(c.Count(n) && n==3);
  assert(c.List("","","","","%",10,0,rows) && rows.size()==1 && rows[0].title=="100% Jazz");
  // An empty scan batch must not remove an offline source or any of its tracks.
  assert(c.ApplyBatch({}));
  assert(c.List("nas","","","","",10,0,rows) && rows.size()==1);
  assert(!c.ApplyBatch(std::vector<mp3library::Track>(513,extra)));
  std::vector<mp3library::Group> groups;
  assert(c.Groups(mp3library::GroupKind::Artist,"",10,0,groups) && groups.size()==1 && groups[0].count==3);
  assert(c.Groups(mp3library::GroupKind::Genre,"local",10,0,groups) && groups.size()==1 && groups[0].count==2);
  assert(c.Groups(mp3library::GroupKind::Album,"",10,0,groups) && groups.size()==2);
  assert(c.Groups(mp3library::GroupKind::Album,"local",10,0,groups) && groups.size()==1);
  assert(groups[0].artist=="Various Artists" && groups[0].count==2);
  assert(groups[0].artworkTrack=="A/02.flac");
  // Same-name albums from separate sources keep their own artwork candidate.
  assert(c.Groups(mp3library::GroupKind::Album,"nas",10,0,groups) && groups.size()==1);
  assert(groups[0].source=="nas" && groups[0].artworkTrack=="A/01.flac");
  // Both deterministic and sampled pages resolve their own source/path IDs
  // with the same reusable prepared lookup, including filtered albums.
  for(bool random:{false,true}) {
    assert(c.Groups(mp3library::GroupKind::Album,"",10,0,groups,"Künstler",true,"Jazz",random));
    assert(groups.size()==2);
    for(const auto &group:groups) {
      sqlite3_int64 expected=0;
      assert(c.TrackIdForPath(group.source,group.artworkTrack,expected));
      assert(group.id>0 && group.id==expected);
      assert(group.count==(group.source=="nas"?1:2));
      assert(group.artworkTrack==(group.source=="nas"?"A/01.flac":"A/02.flac"));
    }
  }
  assert(c.Groups(mp3library::GroupKind::Album,"local",10,0,groups) && groups.size()==1);
  assert(c.List(groups[0].source,"",groups[0].name,"","",10,0,rows,&groups[0].artist) && rows.size()==2);
  assert(c.Groups(mp3library::GroupKind::Album,"",10,0,groups,"",false,"Jazz",true)&&groups.size()==2);
  for(const auto &group:groups) {
    assert(group.id==0);
    assert(group.artworkTrack==(group.source=="nas"?"A/01.flac":"A/02.flac"));
  }
  assert(!c.Groups(mp3library::GroupKind::Album,"",0,0,groups));
  // A separate read-only connection can browse an existing catalog without
  // creating a database, taking a write transaction or changing any rows.
  mp3library::Catalog reader;
  assert(reader.OpenReadOnly(path));
  assert(reader.Count(n) && n==3);
  assert(reader.List("nas","","","","",10,0,rows) && rows.size()==1);
  assert(reader.Groups(mp3library::GroupKind::Album,"nas",10,0,groups) && groups.size()==1);
  assert(groups[0].artworkTrack=="A/01.flac");
  assert(reader.Groups(mp3library::GroupKind::Artist,"",10,0,groups) && groups.size()==1);
  int callbacks=0;
  reader.SetProgressHandler(1,[](void *ctx){++*static_cast<int *>(ctx); return 1;},&callbacks);
  assert(!reader.List("","","","","Jazz",10,0,rows) && callbacks>0);
  reader.SetProgressHandler(0,nullptr,nullptr);
  assert(reader.List("","","","","Jazz",10,0,rows) && rows.size()==3);
  assert(reader.List("","","","","",10,0,rows,nullptr,false,true) && rows.size()==1 && rows[0].favorite);
  assert(!reader.SetFavorite(1,false));
  assert(!reader.Upsert(extra));
  assert(!reader.ApplyBatch({extra}));
  reader.Close();
  c.Close(); assert(c.Open(path)); assert(c.Count(n) && n==3); c.Close();
  assert(c.OpenForEdit(path));
  assert(c.List("","","","","",10,0,rows,nullptr,false,true) && rows.size()==1 && rows[0].id==1);
  assert(c.SetFavorite(1,false) && c.SetFavorite(1,false));
  using mp3library::PlaylistEdit;
  assert(c.SupportsPlaylists());
  assert(c.EditPlaylist(PlaylistEdit::Create,0,0,"Mix"));
  assert(!c.EditPlaylist(PlaylistEdit::Create,0,0,"Mix"));
  assert(c.EditPlaylist(PlaylistEdit::Append,0,2,"Mix"));
  assert(c.EditPlaylist(PlaylistEdit::Append,0,1,"Mix"));
  assert(c.EditPlaylist(PlaylistEdit::Append,0,2,"Mix"));
  assert(!c.EditPlaylist(PlaylistEdit::Append,0,999999,"Rollback"));
  assert(c.Groups(mp3library::GroupKind::Playlist,"",10,0,groups) && groups.size()==1 && groups[0].count==2);
  assert(groups[0].artworkTrack.empty());
  auto pid=groups[0].id;
  assert(c.List("","","","","",10,0,rows,nullptr,false,false,pid) && rows.size()==2 && rows[0].id==2 && rows[1].id==1);
  assert(c.EditPlaylist(PlaylistEdit::MoveUp,pid,1,""));
  assert(c.List("","","","","",10,0,rows,nullptr,false,false,pid) && rows[0].id==1);
  assert(c.EditPlaylist(PlaylistEdit::MoveDown,pid,1,""));
  assert(c.List("","","","","",10,0,rows,nullptr,false,false,pid) && rows[0].id==2);
  assert(c.EditPlaylist(PlaylistEdit::Rename,pid,0,"New mix"));
  c.Close();
  // Reconstruct a v4 catalog, keeping the playlist and its stable IDs.
  assert(sqlite3_open(path,&db)==SQLITE_OK);
  assert(sqlite3_exec(db,"ALTER TABLE tracks DROP COLUMN rg_track_gain; ALTER TABLE tracks DROP COLUMN rg_track_peak; "
    "ALTER TABLE tracks DROP COLUMN rg_album_gain; ALTER TABLE tracks DROP COLUMN rg_album_peak; PRAGMA user_version=4;",nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(db); db=nullptr;
  assert(reader.OpenReadOnly(path));
  assert(reader.List("","","","","",10,0,rows,nullptr,false,false,pid) && rows.size()==2 && !rows[0].replayGain.trackGain.valid);
  reader.Close();
  assert(c.Open(path)); c.Close(); // explicit transactional v4 -> v5 migration
  // Remove v6 indexes to reconstruct v5; readers must not migrate it.
  assert(sqlite3_open(path,&db)==SQLITE_OK);
  assert(sqlite3_exec(db,"DROP INDEX tracks_browse_order; DROP INDEX tracks_album_identity; DROP INDEX tracks_artist_exact; DROP INDEX tracks_genre_exact; PRAGMA user_version=5;",nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(db); db=nullptr;
  assert(reader.OpenReadOnly(path));
  assert(reader.List("","","","","",10,0,rows,nullptr,false,false,pid) && rows.size()==2);
  reader.Close();
  assert(c.Open(path)); c.Close();
  assert(c.OpenForEdit(path));
  assert(c.Groups(mp3library::GroupKind::Playlist,"",10,0,groups) && groups.size()==1 && groups[0].name=="New mix");
  assert(c.EditPlaylist(PlaylistEdit::Remove,pid,2,""));
  assert(c.List("","","","","",10,0,rows,nullptr,false,false,pid) && rows.size()==1 && rows[0].id==1);
  assert(c.EditPlaylist(PlaylistEdit::Delete,pid,0,""));
  assert(c.Count(n) && n==3);
  assert(c.Groups(mp3library::GroupKind::Playlist,"",10,0,groups) && groups.empty());
  assert(c.List("","","","","",10,0,rows,nullptr,false,true) && rows.empty()); c.Close();
  assert(sqlite3_open(path,&db)==SQLITE_OK);
  s=nullptr;
  assert(sqlite3_prepare_v2(db,"SELECT id,title,size FROM tracks WHERE source='nas'",-1,&s,nullptr)==SQLITE_OK);
  assert(sqlite3_step(s)==SQLITE_ROW && sqlite3_column_int64(s,0)==1);
  assert(std::string((const char*)sqlite3_column_text(s,1))=="Updated");
  assert(sqlite3_column_int64(s,2)==12345678901LL); sqlite3_finalize(s);
  assert(sqlite3_exec(db,"PRAGMA user_version=99",nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(db); assert(!reader.OpenReadOnly(path)); assert(!c.Open(path)); unlink(path);
  assert(!reader.OpenReadOnly(path)); assert(access(path,F_OK)!=0);
  char foreign[]="/tmp/vdr-mp3-foreign-test-XXXXXX";
  fd=mkstemp(foreign); assert(fd>=0); close(fd);
  assert(sqlite3_open(foreign,&db)==SQLITE_OK);
  assert(sqlite3_exec(db,"CREATE TABLE unrelated(value TEXT)",nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(db); assert(!reader.OpenReadOnly(foreign)); assert(!c.Open(foreign)); unlink(foreign);
  // Explicit version 1 fixture, matching the original catalog schema.
  char legacy[]="/tmp/vdr-mp3-v1-test-XXXXXX";
  fd=mkstemp(legacy); assert(fd>=0); close(fd);
  assert(sqlite3_open(legacy,&db)==SQLITE_OK);
  const char *v1="CREATE TABLE tracks(id INTEGER PRIMARY KEY,source TEXT NOT NULL,path TEXT NOT NULL,"
    "title TEXT NOT NULL,artist TEXT NOT NULL,album TEXT NOT NULL,album_artist TEXT NOT NULL,genre TEXT NOT NULL,"
    "disc INTEGER NOT NULL,track INTEGER NOT NULL,year INTEGER NOT NULL,duration_ms INTEGER NOT NULL,"
    "size INTEGER NOT NULL,mtime INTEGER NOT NULL,UNIQUE(source,path));"
    "INSERT INTO tracks VALUES(42,'nas','old.flac','Old','Artist','Album','','',1,1,2024,1000,50,10);"
    "PRAGMA application_id=1447907920; PRAGMA user_version=1;";
  assert(sqlite3_exec(db,v1,nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(db);
  assert(!reader.OpenReadOnly(legacy)); // no implicit migration from a reader
  // Reconstruct an existing v2 catalog without favorites. It stays readable.
  assert(sqlite3_open(legacy,&db)==SQLITE_OK);
  assert(sqlite3_exec(db,"ALTER TABLE tracks ADD COLUMN fingerprint TEXT NOT NULL DEFAULT ''; PRAGMA user_version=2;",nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(db);
  assert(reader.OpenReadOnly(legacy) && !reader.SupportsFavorites());
  assert(reader.List("","","","","",10,0,rows) && rows.size()==1 && rows[0].id==42 && !rows[0].favorite && !rows[0].replayGain.trackGain.valid);
  assert(!reader.List("","","","","",10,0,rows,nullptr,false,true));
  reader.Close();
  assert(!reader.OpenForEdit(legacy));
  assert(c.Open(legacy) && c.SupportsFavorites() && c.SupportsPlaylists()); assert(c.Count(n) && n==1);
  assert(reader.OpenReadOnly(legacy)); assert(reader.Count(n) && n==1); reader.Close();
  bool current=true;
  assert(c.IsCurrent("nas","old.flac","fp1",current) && !current);
  assert(c.List("nas","","","","",10,0,rows) && rows[0].id==42);
  mp3library::Track migrated=rows[0]; migrated.fingerprint="fp1";
  assert(c.Upsert(migrated));
  assert(c.IsCurrent("nas","old.flac","fp1",current) && current);
  assert(c.IsCurrent("nas","old.flac","fp2",current) && !current);
  c.Close(); assert(c.Open(legacy));
  assert(c.List("nas","","","","",10,0,rows) && rows.size()==1 && rows[0].id==42);
  assert(c.IsCurrent("nas","old.flac","fp1",current) && current);
  c.Close(); unlink(legacy);
  assert(c.Open(":memory:")); assert(!c.Upsert(mp3library::Track())); c.Close();
  std::puts("music library smoke test passed");
}
