// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_LIBRARY_H
#define VDR_MP3_MUSIC_LIBRARY_H

#include <sqlite3.h>
#include <string>

// Standalone catalog core. Own and use each instance on one worker thread.
// The caller supplies the local database path; no VDR or Suite dependency.
namespace mp3library {
struct Track {
  std::string source, path, title, artist, album, albumArtist, genre;
  int disc=0, number=0, year=0;
  sqlite3_int64 durationMs=0, size=0, mtime=0;
};

class Catalog {
  sqlite3 *db=nullptr;
  std::string error;
  Catalog(const Catalog&)=delete;
  Catalog& operator=(const Catalog&)=delete;
  bool Fail(const char *message) { error=message; return false; }
  bool Exec(const char *sql) {
    return sqlite3_exec(db,sql,nullptr,nullptr,nullptr)==SQLITE_OK || Fail(sqlite3_errmsg(db));
  }
  bool Scalar(const char *sql, sqlite3_int64 &value) {
    sqlite3_stmt *s=nullptr;
    if(sqlite3_prepare_v2(db,sql,-1,&s,nullptr)!=SQLITE_OK) return Fail(sqlite3_errmsg(db));
    bool ok=sqlite3_step(s)==SQLITE_ROW;
    if(ok) value=sqlite3_column_int64(s,0); else Fail(sqlite3_errmsg(db));
    sqlite3_finalize(s);
    return ok;
  }
public:
  Catalog()=default;
  ~Catalog() { Close(); }
  const std::string &Error() const { return error; }
  void Close() { if(db) sqlite3_close(db); db=nullptr; }
  bool Open(const std::string &path) {
    Close(); error.clear();
    if(path.empty()) return Fail("empty catalog path");
    if(sqlite3_open_v2(path.c_str(),&db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE,nullptr)!=SQLITE_OK) {
      Fail(db ? sqlite3_errmsg(db) : "cannot open catalog"); Close(); return false;
    }
    sqlite3_busy_timeout(db,1000);
    sqlite3_int64 id=0, version=0, objects=0;
    bool ok=Exec("BEGIN IMMEDIATE") && Scalar("PRAGMA application_id",id) && Scalar("PRAGMA user_version",version);
    if(ok && id==0 && version==0) {
      ok=Scalar("SELECT count(*) FROM sqlite_master WHERE name NOT LIKE 'sqlite_%'",objects);
      if(ok && objects!=0) ok=Fail("refusing to initialize nonempty database");
      if(ok) ok=Exec(
        "CREATE TABLE tracks(id INTEGER PRIMARY KEY,source TEXT NOT NULL,path TEXT NOT NULL,"
        "title TEXT NOT NULL,artist TEXT NOT NULL,album TEXT NOT NULL,album_artist TEXT NOT NULL,genre TEXT NOT NULL,"
        "disc INTEGER NOT NULL,track INTEGER NOT NULL,year INTEGER NOT NULL,duration_ms INTEGER NOT NULL,"
        "size INTEGER NOT NULL,mtime INTEGER NOT NULL,UNIQUE(source,path));"
        "CREATE INDEX tracks_artist ON tracks(artist COLLATE NOCASE,album COLLATE NOCASE);"
        "CREATE INDEX tracks_album ON tracks(album_artist COLLATE NOCASE,album COLLATE NOCASE,disc,track);"
        "CREATE INDEX tracks_genre ON tracks(genre COLLATE NOCASE);"
        "PRAGMA application_id=1447907920; PRAGMA user_version=1;");
    } else if(ok && (id!=1447907920 || version!=1)) ok=Fail("unsupported catalog identity or schema version");
    if(ok) ok=Exec("COMMIT");
    if(!ok) { sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr); Close(); }
    return ok;
  }
  bool Upsert(const Track &t) {
    error.clear();
    if(!db) return Fail("catalog not open");
    if(t.source.empty() || t.path.empty() || t.size<0 || t.durationMs<0) return Fail("invalid track");
    const char *sql="INSERT INTO tracks(source,path,title,artist,album,album_artist,genre,disc,track,year,duration_ms,size,mtime) "
      "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(source,path) DO UPDATE SET title=excluded.title,"
      "artist=excluded.artist,album=excluded.album,album_artist=excluded.album_artist,genre=excluded.genre,"
      "disc=excluded.disc,track=excluded.track,year=excluded.year,duration_ms=excluded.duration_ms,size=excluded.size,mtime=excluded.mtime";
    sqlite3_stmt *s=nullptr;
    if(sqlite3_prepare_v2(db,sql,-1,&s,nullptr)!=SQLITE_OK) return Fail(sqlite3_errmsg(db));
    const std::string *fields[]={&t.source,&t.path,&t.title,&t.artist,&t.album,&t.albumArtist,&t.genre};
    bool ok=true;
    for(int i=0;i<7 && ok;i++) ok=sqlite3_bind_text(s,i+1,fields[i]->c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK;
    sqlite3_int64 values[]={t.disc,t.number,t.year,t.durationMs,t.size,t.mtime};
    for(int i=0;i<6 && ok;i++) ok=sqlite3_bind_int64(s,i+8,values[i])==SQLITE_OK;
    if(ok) ok=sqlite3_step(s)==SQLITE_DONE;
    if(!ok) Fail(sqlite3_errmsg(db));
    sqlite3_finalize(s);
    return ok;
  }
  bool Count(sqlite3_int64 &n) {
    error.clear();
    return db ? Scalar("SELECT count(*) FROM tracks",n) : Fail("catalog not open");
  }
};
}
#endif
