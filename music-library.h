// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_LIBRARY_H
#define VDR_MP3_MUSIC_LIBRARY_H

#include <sqlite3.h>
#include <algorithm>
#include <string>
#include <cstdint>
#include <vector>
#include <utility>
#include "music-fold.h"
#include "music-replaygain.h"

// Standalone catalog core. Own and use each instance on one worker thread.
// The caller supplies the local database path; no VDR or Suite dependency.
namespace mp3library {
struct Track {
  sqlite3_int64 id=0;
  std::string source, path, title, artist, album, albumArtist, genre;
  int disc=0, number=0, year=0;
  sqlite3_int64 durationMs=0, size=0, mtime=0;
  // Unknown fingerprints (legacy or manually inserted tracks) must be rescanned.
  std::string fingerprint;
  bool favorite=false;
  ReplayGain replayGain;
};

// Stable source alias for external album identity. Not a credential or
// filesystem path. Resolve against exact native source keys and reject
// an ambiguous alias rather than ever selecting the wrong source.
inline std::string AlbumSourceAlias(const std::string &source) {
  std::uint64_t first=14695981039346656037ULL,second=7809847782465536322ULL;
  for(unsigned char c:source) { first=(first^c)*1099511628211ULL; second=(second^c)*1099511628211ULL; }
  const char hex[]="0123456789abcdef";
  std::string out;
  for(std::uint64_t value:{first,second})
    for(int shift=60;shift>=0;shift-=4) out+=hex[(value>>shift)&15U];
  return out;
}
inline bool ValidAlbumSourceAlias(const std::string &alias) {
  if(alias.size()!=32) return false;
  for(char c:alias) if(!((c>='0'&&c<='9')||(c>='a'&&c<='f'))) return false;
  return true;
}

enum class GroupKind { Artist, Album, Genre, Playlist };
struct Group {
  std::string name, artist, source;
  // Deterministic candidate for asynchronous album artwork; not an absolute path.
  std::string artworkTrack;
  sqlite3_int64 count=0,id=0;
};

enum class PlaylistEdit { Create, Append, Remove, Rename, Delete, MoveUp, MoveDown };

class Catalog {
  sqlite3 *db=nullptr;
  sqlite3_stmt *artworkStmt=nullptr;
  int schema=0;
  std::string error;
  int (*busyCancel)(void *)=nullptr;
  void *busyContext=nullptr;
  static int ReaderBusy(void *context,int attempt) {
    auto &self=*static_cast<Catalog*>(context);
    // Preserve the existing nominal one-second SQLite lock budget, but
    // stop waiting when this request has been superseded or cancelled.
    if(attempt>=100 || self.busyCancel(self.busyContext)) return 0;
    sqlite3_sleep(10);
    return self.busyCancel(self.busyContext)?0:1;
  }
  Catalog(const Catalog&)=delete;
  Catalog& operator=(const Catalog&)=delete;
  bool Fail(const char *message) { error=message; return false; }
  static void FoldSql(sqlite3_context *context,int,sqlite3_value **args) {
    try {
      const auto *text=sqlite3_value_text(args[0]);
      if(!text) { sqlite3_result_null(context); return; }
      const std::string folded=FoldSearch(std::string(reinterpret_cast<const char *>(text),sqlite3_value_bytes(args[0])));
      sqlite3_result_text(context,folded.data(),static_cast<int>(folded.size()),SQLITE_TRANSIENT);
    } catch(...) { sqlite3_result_error_nomem(context); }
  }
  bool RegisterSearch() {
    return sqlite3_create_function_v2(db,"music_fold",1,SQLITE_UTF8|SQLITE_DETERMINISTIC,
      nullptr,FoldSql,nullptr,nullptr,nullptr)==SQLITE_OK || Fail(sqlite3_errmsg(db));
  }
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
  // Register on the owning thread only. The caller keeps context alive until
  // this connection closes; SQLite invokes the callback during VM execution.
  void SetProgressHandler(int instructions,int (*callback)(void *),void *context) {
    if(db) sqlite3_progress_handler(db,instructions,callback,context);
  }
  void Close() {
    sqlite3_finalize(artworkStmt);artworkStmt=nullptr;
    if(db) sqlite3_close(db);
    db=nullptr;schema=0;busyCancel=nullptr;busyContext=nullptr;
  }
  // An idle read-only connection may be reused by its owning worker. The
  // Unix VFS checks whether the open database has been replaced or removed.
  // Unsupported VFS implementations simply take the existing reopen path.
  bool ReusableReadOnly() const {
    int moved=1;
    return db&&sqlite3_db_readonly(db,"main")==1&&sqlite3_get_autocommit(db)&&
      sqlite3_file_control(db,"main",SQLITE_FCNTL_HAS_MOVED,&moved)==SQLITE_OK&&!moved;
  }
  bool RefreshReadOnlyIdentity() {
    error.clear();
    sqlite3_int64 id=0,version=0;
    if(!db||sqlite3_db_readonly(db,"main")!=1)return Fail("catalog not read-only");
    if(!Scalar("PRAGMA application_id",id)||!Scalar("PRAGMA user_version",version))return false;
    if(id!=1447907920||version<2||version>6)return Fail("unsupported catalog identity or schema version");
    schema=static_cast<int>(version);
    return true;
  }
  bool SupportsFavorites() const { return schema>=3; }
  bool SupportsPlaylists() const { return schema>=4; }
  bool Open(const std::string &path) {
    Close(); error.clear();
    if(path.empty()) return Fail("empty catalog path");
    if(sqlite3_open_v2(path.c_str(),&db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE,nullptr)!=SQLITE_OK) {
      Fail(db ? sqlite3_errmsg(db) : "cannot open catalog"); Close(); return false;
    }
    sqlite3_busy_timeout(db,1000);
    if(!RegisterSearch()) { Close(); return false; }
    sqlite3_int64 id=0, version=0, objects=0;
    bool ok=Exec("PRAGMA foreign_keys=ON") && Exec("BEGIN IMMEDIATE") && Scalar("PRAGMA application_id",id) && Scalar("PRAGMA user_version",version);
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
    } else if(ok && (id!=1447907920 || (version<1 || version>6))) ok=Fail("unsupported catalog identity or schema version");
    if(ok && version<2) ok=Exec("ALTER TABLE tracks ADD COLUMN fingerprint TEXT NOT NULL DEFAULT ''; PRAGMA user_version=2;");
    if(ok && version<3) ok=Exec(
      "CREATE TABLE favorites(track_id INTEGER PRIMARY KEY REFERENCES tracks(id) ON DELETE CASCADE);"
      "PRAGMA user_version=3;");
    if(ok && version<4) ok=Exec(
      "CREATE TABLE playlists(id INTEGER PRIMARY KEY AUTOINCREMENT,name TEXT NOT NULL UNIQUE);"
      "CREATE TABLE playlist_tracks(playlist_id INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE,"
      "track_id INTEGER NOT NULL REFERENCES tracks(id) ON DELETE CASCADE,position INTEGER NOT NULL,"
      "PRIMARY KEY(playlist_id,track_id));"
      "CREATE INDEX playlist_order ON playlist_tracks(playlist_id,position);"
      "PRAGMA user_version=4;");
    if(ok && version<5) ok=Exec(
      "ALTER TABLE tracks ADD COLUMN rg_track_gain REAL;"
      "ALTER TABLE tracks ADD COLUMN rg_track_peak REAL;"
      "ALTER TABLE tracks ADD COLUMN rg_album_gain REAL;"
      "ALTER TABLE tracks ADD COLUMN rg_album_peak REAL;"
      "PRAGMA user_version=5;");
    // Index expressions must match the query's exact effective album artist
    // and collation. No optional Unicode extension is needed to open v6.
    if(ok && version<6) ok=Exec(
      "CREATE INDEX IF NOT EXISTS tracks_browse_order ON tracks(COALESCE(NULLIF(album_artist,''),artist) COLLATE NOCASE,album COLLATE NOCASE,disc,track,title COLLATE NOCASE,id);"
      "CREATE INDEX IF NOT EXISTS tracks_album_identity ON tracks(source,album,COALESCE(NULLIF(album_artist,''),artist),disc,track,title COLLATE NOCASE,id);"
      "CREATE INDEX IF NOT EXISTS tracks_artist_exact ON tracks(artist);"
      "CREATE INDEX IF NOT EXISTS tracks_genre_exact ON tracks(genre);"
      "PRAGMA user_version=6;");
    if(ok) ok=Exec("COMMIT");
    if(ok) schema=6;
    if(!ok) { sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr); Close(); }
    return ok;
  }
  // Readers must not create or migrate a database. Open only an initialized
  // local catalog of the supported schema; use this on a background thread.
  // Optional cancellation context must outlive the connection.
  bool OpenReadOnly(const std::string &path,int (*cancel)(void *)=nullptr,void *context=nullptr) {
    return OpenExisting(path,false,cancel,context);
  }
  // Favorites edits are explicit and cannot create or migrate a database.
  bool OpenForEdit(const std::string &path) { return OpenExisting(path,true); }
private:
  bool OpenExisting(const std::string &path,bool writable,int (*cancel)(void *)=nullptr,void *context=nullptr) {
    Close(); error.clear();
    if(path.empty()) return Fail("empty catalog path");
    if(sqlite3_open_v2(path.c_str(),&db,writable?SQLITE_OPEN_READWRITE:SQLITE_OPEN_READONLY,nullptr)!=SQLITE_OK) {
      Fail(db ? sqlite3_errmsg(db) : "cannot open catalog"); Close(); return false;
    }
    busyCancel=cancel; busyContext=context;
    if(cancel) sqlite3_busy_handler(db,ReaderBusy,this);
    else sqlite3_busy_timeout(db,1000);
    if(!RegisterSearch()) { Close(); return false; }
    sqlite3_int64 id=0,version=0;
    bool ok=Exec("PRAGMA foreign_keys=ON") && Scalar("PRAGMA application_id",id) && Scalar("PRAGMA user_version",version);
    if(ok && (id!=1447907920 || (version<2 || version>6))) ok=Fail("unsupported catalog identity or schema version");
    if(ok && writable && version<3) ok=Fail("scan to upgrade catalog for favorites");
    if(ok) schema=static_cast<int>(version);
    else Close();
    return ok;
  }
public:
  bool SetFavorite(sqlite3_int64 id,bool favorite) {
    error.clear();
    if(!db || !SupportsFavorites()) return Fail("scan to upgrade catalog for favorites");
    if(id<=0) return Fail("invalid track ID");
    if(sqlite3_db_readonly(db,"main")!=0) return Fail("catalog is read-only");
    if(!Exec("BEGIN IMMEDIATE")) return false;
    sqlite3_stmt *s=nullptr;
    bool ok=sqlite3_prepare_v2(db,"SELECT 1 FROM tracks WHERE id=?1",-1,&s,nullptr)==SQLITE_OK;
    if(ok) ok=sqlite3_bind_int64(s,1,id)==SQLITE_OK;
    if(ok) {
      const int rc=sqlite3_step(s);
      if(rc==SQLITE_DONE) ok=Fail("track no longer exists");
      else ok=rc==SQLITE_ROW;
    }
    sqlite3_finalize(s); s=nullptr;
    if(ok) {
      const char *sql=favorite?"INSERT OR IGNORE INTO favorites(track_id) VALUES(?1)":
                                "DELETE FROM favorites WHERE track_id=?1";
      ok=sqlite3_prepare_v2(db,sql,-1,&s,nullptr)==SQLITE_OK &&
         sqlite3_bind_int64(s,1,id)==SQLITE_OK && sqlite3_step(s)==SQLITE_DONE;
      sqlite3_finalize(s);
    }
    if(ok) ok=Exec("COMMIT");
    if(!ok) {
      if(error.empty()) Fail(sqlite3_errmsg(db));
      sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);
    }
    return ok;
  }
  // All edits are explicit, serialized transactions. A playlist contains
  // unique tracks in insertion order. Removing an entry never removes audio.
  bool EditPlaylist(PlaylistEdit action,sqlite3_int64 id,sqlite3_int64 track,
                    const std::string &name) {
    error.clear();
    if(!db || !SupportsPlaylists()) return Fail("scan to upgrade catalog for playlists");
    if(sqlite3_db_readonly(db,"main")!=0) return Fail("catalog is read-only");
    if((action==PlaylistEdit::Create || action==PlaylistEdit::Append || action==PlaylistEdit::Rename) &&
       (name.empty() || name.size()>255 || name.find_first_not_of(" \t\r\n")==std::string::npos ||
        name.find('\0')!=std::string::npos)) return Fail("invalid playlist name");
    if(!Exec("BEGIN IMMEDIATE")) return false;
    auto statement=[&](const char *sql,sqlite3_int64 a,sqlite3_int64 b,const std::string &n,int bindings) {
      sqlite3_stmt *s=nullptr;
      bool ok=sqlite3_prepare_v2(db,sql,-1,&s,nullptr)==SQLITE_OK;
      if(ok && bindings>=1) ok=sqlite3_bind_int64(s,1,a)==SQLITE_OK;
      if(ok && bindings>=2) ok=sqlite3_bind_int64(s,2,b)==SQLITE_OK;
      if(ok && bindings>=3) ok=sqlite3_bind_text(s,3,n.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK;
      if(ok) ok=sqlite3_step(s)==SQLITE_DONE;
      if(!ok) Fail(sqlite3_errmsg(db));
      sqlite3_finalize(s);
      return ok;
    };
    auto lookup=[&](const char *sql,sqlite3_int64 a,sqlite3_int64 b,sqlite3_int64 &value) {
      sqlite3_stmt *s=nullptr;
      bool ok=sqlite3_prepare_v2(db,sql,-1,&s,nullptr)==SQLITE_OK &&
        sqlite3_bind_int64(s,1,a)==SQLITE_OK;
      if(ok && sqlite3_bind_parameter_count(s)>1) ok=sqlite3_bind_int64(s,2,b)==SQLITE_OK;
      if(ok) {
        int rc=sqlite3_step(s);
        if(rc==SQLITE_ROW) value=sqlite3_column_int64(s,0);
        else ok=Fail(rc==SQLITE_DONE?"playlist entry no longer exists":sqlite3_errmsg(db));
      } else Fail(sqlite3_errmsg(db));
      sqlite3_finalize(s);
      return ok;
    };
    bool ok=true;
    if(action==PlaylistEdit::Create || action==PlaylistEdit::Append) {
      if(action==PlaylistEdit::Create)
        ok=statement("INSERT INTO playlists(name) VALUES(?3)",0,0,name,3);
      else {
        ok=statement("INSERT OR IGNORE INTO playlists(name) VALUES(?3)",0,0,name,3);
        // Foreign keys reject a vanished track; a duplicate append is idempotent.
        if(ok) ok=statement("INSERT OR IGNORE INTO playlist_tracks(playlist_id,track_id,position) "
          "SELECT id,?2,COALESCE((SELECT max(position) FROM playlist_tracks WHERE playlist_id=playlists.id),0)+1 "
          "FROM playlists WHERE name=?3",0,track,name,3);
      }
    } else {
      sqlite3_int64 exists=0;
      ok=lookup("SELECT id FROM playlists WHERE id=?1",id,0,exists);
      if(ok) switch(action) {
        case PlaylistEdit::Rename:
          ok=statement("UPDATE playlists SET name=?3 WHERE id=?1",id,0,name,3); break;
        case PlaylistEdit::Delete:
          ok=statement("DELETE FROM playlists WHERE id=?1",id,0,"",1); break;
        case PlaylistEdit::Remove:
          ok=statement("DELETE FROM playlist_tracks WHERE playlist_id=?1 AND track_id=?2",id,track,"",2); break;
        case PlaylistEdit::MoveUp:
        case PlaylistEdit::MoveDown: {
          sqlite3_int64 pos=0;
          ok=lookup("SELECT position FROM playlist_tracks WHERE playlist_id=?1 AND track_id=?2",id,track,pos);
          if(ok) {
            // Use a materialized pair of positions before either row is updated.
            sqlite3_int64 other=0;
            const char *neighbor=action==PlaylistEdit::MoveUp?
              "SELECT COALESCE(max(position),0) FROM playlist_tracks WHERE playlist_id=?1 AND position<?2":
              "SELECT COALESCE(min(position),0) FROM playlist_tracks WHERE playlist_id=?1 AND position>?2";
            ok=lookup(neighbor,id,pos,other);
            if(ok && other) {
              sqlite3_stmt *s=nullptr;
              ok=sqlite3_prepare_v2(db,"UPDATE playlist_tracks SET position=CASE WHEN position=?2 THEN ?3 ELSE ?2 END "
                "WHERE playlist_id=?1 AND position IN (?2,?3)",-1,&s,nullptr)==SQLITE_OK &&
                sqlite3_bind_int64(s,1,id)==SQLITE_OK && sqlite3_bind_int64(s,2,pos)==SQLITE_OK &&
                sqlite3_bind_int64(s,3,other)==SQLITE_OK && sqlite3_step(s)==SQLITE_DONE;
              if(!ok) Fail(sqlite3_errmsg(db));
              sqlite3_finalize(s);
            }
          }
          break;
        }
        default: ok=Fail("invalid playlist edit"); break;
      }
    }
    if(ok) ok=Exec("COMMIT");
    if(!ok) sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);
    return ok;
  }
  bool Upsert(const Track &t) {
    error.clear();
    if(!db) return Fail("catalog not open");
    if(t.source.empty() || t.path.empty() || t.size<0 || t.durationMs<0) return Fail("invalid track");
    const char *sql="INSERT INTO tracks(source,path,title,artist,album,album_artist,genre,disc,track,year,duration_ms,size,mtime,fingerprint,rg_track_gain,rg_track_peak,rg_album_gain,rg_album_peak) "
      "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(source,path) DO UPDATE SET title=excluded.title,"
      "artist=excluded.artist,album=excluded.album,album_artist=excluded.album_artist,genre=excluded.genre,"
      "disc=excluded.disc,track=excluded.track,year=excluded.year,duration_ms=excluded.duration_ms,size=excluded.size,mtime=excluded.mtime,fingerprint=excluded.fingerprint,"
      "rg_track_gain=excluded.rg_track_gain,rg_track_peak=excluded.rg_track_peak,"
      "rg_album_gain=excluded.rg_album_gain,rg_album_peak=excluded.rg_album_peak";
    sqlite3_stmt *s=nullptr;
    if(sqlite3_prepare_v2(db,sql,-1,&s,nullptr)!=SQLITE_OK) return Fail(sqlite3_errmsg(db));
    const std::string *fields[]={&t.source,&t.path,&t.title,&t.artist,&t.album,&t.albumArtist,&t.genre};
    bool ok=true;
    for(int i=0;i<7 && ok;i++) ok=sqlite3_bind_text(s,i+1,fields[i]->c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK;
    sqlite3_int64 values[]={t.disc,t.number,t.year,t.durationMs,t.size,t.mtime};
    for(int i=0;i<6 && ok;i++) ok=sqlite3_bind_int64(s,i+8,values[i])==SQLITE_OK;
    if(ok) ok=sqlite3_bind_text(s,14,t.fingerprint.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK;
    const GainValue gains[]={t.replayGain.trackGain,t.replayGain.trackPeak,t.replayGain.albumGain,t.replayGain.albumPeak};
    for(int i=0;i<4 && ok;++i) {
      const bool valid=gains[i].valid && ValidGain(gains[i].value,(i%2)!=0);
      ok=(valid?sqlite3_bind_double(s,15+i,gains[i].value):sqlite3_bind_null(s,15+i))==SQLITE_OK;
    }
    if(ok) ok=sqlite3_step(s)==SQLITE_DONE;
    if(!ok) Fail(sqlite3_errmsg(db));
    sqlite3_finalize(s);
    return ok;
  }
  // A fingerprint is opaque, includes the scanner/probe revision, and is
  // valid only for this source and relative path.
  bool IsCurrent(const std::string &source,const std::string &path,
                 const std::string &fingerprint,bool &current) {
    error.clear(); current=false;
    if(!db) return Fail("catalog not open");
    if(fingerprint.empty()) return true;
    sqlite3_stmt *s=nullptr;
    const char *sql="SELECT 1 FROM tracks WHERE source=?1 AND path=?2 AND fingerprint=?3";
    if(sqlite3_prepare_v2(db,sql,-1,&s,nullptr)!=SQLITE_OK) return Fail(sqlite3_errmsg(db));
    bool ok=sqlite3_bind_text(s,1,source.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK
      && sqlite3_bind_text(s,2,path.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK
      && sqlite3_bind_text(s,3,fingerprint.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK;
    int rc=ok ? sqlite3_step(s) : SQLITE_ERROR;
    current=rc==SQLITE_ROW;
    ok=rc==SQLITE_ROW || rc==SQLITE_DONE;
    if(!ok) Fail(sqlite3_errmsg(db));
    sqlite3_finalize(s);
    return ok;
  }
  // Private artwork projection: only the exact row identity and native
  // source/path are needed. Do not fetch tags, favorites, ReplayGain or
  // sort a one-row result. Missing IDs are successful empty results.
  bool ArtworkTrack(sqlite3_int64 id,std::vector<Track> &out) {
    error.clear();out.clear();
    if(!db || id<=0)return Fail("invalid artwork track identity");
    if(!artworkStmt&&sqlite3_prepare_v2(db,"SELECT id,source,path FROM tracks WHERE id=?1",-1,&artworkStmt,nullptr)!=SQLITE_OK)
      return Fail(sqlite3_errmsg(db));
    sqlite3_stmt *s=artworkStmt;
    bool ok=sqlite3_bind_int64(s,1,id)==SQLITE_OK;
    const int rc=ok?sqlite3_step(s):SQLITE_ERROR;
    Track row;
    if(rc==SQLITE_ROW) {
      row.id=sqlite3_column_int64(s,0);
      const auto *source=sqlite3_column_text(s,1);
      const auto *path=sqlite3_column_text(s,2);
      ok=source&&path;
      if(ok) {
        row.source=reinterpret_cast<const char*>(source);
        row.path=reinterpret_cast<const char*>(path);
      }
    } else ok=rc==SQLITE_DONE;
    if(!ok)Fail(sqlite3_errmsg(db));
    // Reset releases the read transaction; no cursor or snapshot is held
    // while the artwork renderer works or the reader is idle.
    if(sqlite3_reset(s)!=SQLITE_OK&&ok)ok=Fail(sqlite3_errmsg(db));
    if(sqlite3_clear_bindings(s)!=SQLITE_OK&&ok)ok=Fail(sqlite3_errmsg(db));
    if(ok&&rc==SQLITE_ROW)out.push_back(std::move(row));
    return ok;
  }
  // Exact source/path identity uses the existing UNIQUE index.
  bool TrackIdForPath(const std::string &source,const std::string &path,sqlite3_int64 &id) {
    id=0;
    if(!db || source.empty() || path.empty()) return Fail("invalid track path identity");
    sqlite3_stmt *s=nullptr;
    if(sqlite3_prepare_v2(db,"SELECT id FROM tracks WHERE source=?1 AND path=?2",-1,&s,nullptr)!=SQLITE_OK)
      return Fail(sqlite3_errmsg(db));
    bool ok=sqlite3_bind_text(s,1,source.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK &&
      sqlite3_bind_text(s,2,path.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK;
    const int rc=ok?sqlite3_step(s):SQLITE_ERROR;
    if(rc==SQLITE_ROW) id=sqlite3_column_int64(s,0);
    ok=rc==SQLITE_ROW || rc==SQLITE_DONE;
    if(!ok) Fail(sqlite3_errmsg(db));
    sqlite3_finalize(s);
    return ok;
  }
  // Seek distinct source keys through the existing source-leading index:
  // one indexed seek per source, not a row-by-row walk over music tracks.
  // Empty output is a valid stale/missing identity; collisions are errors.
  bool ResolveAlbumSourceAlias(const std::string &alias,std::string &source) {
    error.clear(); source.clear();
    if(!db || !ValidAlbumSourceAlias(alias)) return Fail("invalid album source alias");
    sqlite3_stmt *s=nullptr;
    if(sqlite3_prepare_v2(db,"SELECT source FROM tracks WHERE source>?1 ORDER BY source LIMIT 1",-1,&s,nullptr)!=SQLITE_OK)
      return Fail(sqlite3_errmsg(db));
    std::string cursor;
    bool ok=true;
    for(;;) {
      if(busyCancel && busyCancel(busyContext)) { ok=Fail("query cancelled"); break; }
      if(sqlite3_bind_text(s,1,cursor.c_str(),-1,SQLITE_TRANSIENT)!=SQLITE_OK) { ok=Fail(sqlite3_errmsg(db)); break; }
      const int rc=sqlite3_step(s);
      if(rc==SQLITE_DONE) break;
      if(rc!=SQLITE_ROW) { ok=Fail(sqlite3_errmsg(db)); break; }
      const auto *value=sqlite3_column_text(s,0);
      if(!value) { ok=Fail("invalid album source"); break; }
      cursor.assign(reinterpret_cast<const char*>(value),static_cast<std::size_t>(sqlite3_column_bytes(s,0)));
      if(AlbumSourceAlias(cursor)==alias) {
        if(!source.empty()) { ok=Fail("ambiguous album source alias"); break; }
        source=cursor;
      }
      if(sqlite3_reset(s)!=SQLITE_OK) { ok=Fail(sqlite3_errmsg(db)); break; }
    }
    sqlite3_finalize(s);
    if(!ok) source.clear();
    return ok;
  }
  // Each batch is atomic; failed or cancelled scans never delete catalog rows.
  // A scanner must not hold a transaction open during filesystem traversal.
  bool ApplyBatch(const std::vector<Track> &tracks) {
    error.clear();
    if(!db) return Fail("catalog not open");
    if(tracks.size()>512) return Fail("batch limit exceeded");
    if(!Exec("BEGIN IMMEDIATE")) return false;
    for(const Track &t: tracks)
      if(!Upsert(t)) {
        sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);
        return false;
      }
    if(!Exec("COMMIT")) {
      sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);
      return false;
    }
    return true;
  }
  // Empty filters mean all values. Search is literal substring, not SQL LIKE.
  // FoldSearch is optional Unicode case folding, with an ASCII fallback.
  bool List(const std::string &source, const std::string &artist,
            const std::string &album, const std::string &genre,
            const std::string &search, int limit, int offset,
            std::vector<Track> &out, const std::string *albumArtist=nullptr,
            bool wholeAlbum=false,bool favoritesOnly=false,sqlite3_int64 playlistId=0,sqlite3_int64 trackId=0,
            const std::vector<sqlite3_int64> &trackIds={}) {
    error.clear(); out.clear();
    if(!db) return Fail("catalog not open");
    if(wholeAlbum && ((!playlistId && (source.empty() || album.empty() || !albumArtist)) || offset!=0))
      return Fail("album playback requires exact album identity");
    if(limit<1 || limit>(wholeAlbum?4097:512) || offset<0) return Fail("invalid page");
    if(trackId<0) return Fail("invalid track identity");
    std::string exactIds;
    if(!trackIds.empty()) {
      if(trackId||trackIds.size()>12||limit!=static_cast<int>(trackIds.size())||offset)
        return Fail("invalid exact track batch");
      exactIds="AND tracks.id IN (";
      for(std::size_t i=0;i<trackIds.size();++i) {
        if(trackIds[i]<=0||std::find(trackIds.begin(),trackIds.begin()+i,trackIds[i])!=trackIds.begin()+i)
          return Fail("invalid exact track batch identity");
        if(i)exactIds+=',';
        exactIds+="?"+std::to_string(10+i);
      }
      exactIds+=") ";
    }
    if(playlistId && !SupportsPlaylists()) return Fail("scan to upgrade catalog for playlists");
    if(favoritesOnly && !SupportsFavorites()) return Fail("scan to upgrade catalog for favorites");
    const std::string sql=std::string("SELECT id,source,path,title,artist,album,album_artist,genre,disc,track,year,duration_ms,size,mtime,")+
      (SupportsFavorites()?"EXISTS(SELECT 1 FROM favorites AS favorite_check WHERE favorite_check.track_id=tracks.id)":"0")+
      (schema>=5?",rg_track_gain,rg_track_peak,rg_album_gain,rg_album_peak":",NULL,NULL,NULL,NULL")+
      (schema>=2?",fingerprint":",NULL")+
      (playlistId?" FROM playlist_tracks AS entries JOIN tracks ON tracks.id=entries.track_id WHERE entries.playlist_id=?9 ":
       // Drive sparse favorite pages from the small membership table, not the
       // global browse-order index (which otherwise scans every track).
       favoritesOnly?" FROM favorites CROSS JOIN tracks ON tracks.id=favorites.track_id WHERE 1 ":
                     " FROM tracks WHERE 1 ")+
      (source.empty()?"":"AND source=?1 ")+
      (artist.empty()?"":"AND artist=?2 ")+
      (album.empty()?"":"AND album=?3 ")+
      (genre.empty()?"":"AND genre=?4 ")+
      (search.empty()?"":"AND (instr(music_fold(title),?5)>0 OR instr(music_fold(artist),?5)>0 "
      "OR instr(music_fold(album),?5)>0 OR instr(music_fold(album_artist),?5)>0 "
      "OR instr(music_fold(genre),?5)>0) ")+
      (albumArtist?"AND COALESCE(NULLIF(album_artist,''),artist)=?8 ":"")+
      (trackId?"AND tracks.id=?10 ":"")+exactIds+
      (favoritesOnly && playlistId?"AND EXISTS(SELECT 1 FROM favorites WHERE track_id=tracks.id) ":"")+
      (playlistId?"ORDER BY entries.position,id ":
       wholeAlbum?"ORDER BY disc,track,title COLLATE NOCASE,id ":
                  "ORDER BY COALESCE(NULLIF(album_artist,''),artist) COLLATE NOCASE,album COLLATE NOCASE,disc,track,title COLLATE NOCASE,id ")+
      "LIMIT ?6 OFFSET ?7";
    sqlite3_stmt *s=nullptr;
    if(sqlite3_prepare_v2(db,sql.c_str(),-1,&s,nullptr)!=SQLITE_OK) return Fail(sqlite3_errmsg(db));
    const std::string folded=FoldSearch(search);
    const std::string *filters[]={&source,&artist,&album,&genre,&folded};
    bool ok=true;
    for(int i=0;i<5 && ok;i++) ok=sqlite3_bind_text(s,i+1,filters[i]->c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK;
    if(ok) ok=sqlite3_bind_int(s,6,limit)==SQLITE_OK && sqlite3_bind_int(s,7,offset)==SQLITE_OK;
    if(ok && albumArtist) ok=sqlite3_bind_text(s,8,albumArtist->c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK;
    if(ok && playlistId) ok=sqlite3_bind_int64(s,9,playlistId)==SQLITE_OK;
    if(ok && trackId) ok=sqlite3_bind_int64(s,10,trackId)==SQLITE_OK;
    for(std::size_t i=0;i<trackIds.size()&&ok;++i)
      ok=sqlite3_bind_int64(s,static_cast<int>(10+i),trackIds[i])==SQLITE_OK;
    int rc=SQLITE_ERROR;
    if(ok) while((rc=sqlite3_step(s))==SQLITE_ROW) {
      Track t; t.id=sqlite3_column_int64(s,0);
      std::string *fields[]={&t.source,&t.path,&t.title,&t.artist,&t.album,&t.albumArtist,&t.genre};
      for(int i=0;i<7;i++) {
        const unsigned char *v=sqlite3_column_text(s,i+1);
        if(v) *fields[i]=reinterpret_cast<const char*>(v);
      }
      t.disc=sqlite3_column_int(s,8); t.number=sqlite3_column_int(s,9); t.year=sqlite3_column_int(s,10);
      t.durationMs=sqlite3_column_int64(s,11); t.size=sqlite3_column_int64(s,12); t.mtime=sqlite3_column_int64(s,13);
      t.favorite=sqlite3_column_int(s,14)!=0;
      GainValue *gains[]={&t.replayGain.trackGain,&t.replayGain.trackPeak,&t.replayGain.albumGain,&t.replayGain.albumPeak};
      for(int i=0;i<4;++i)
        if(sqlite3_column_type(s,15+i)==SQLITE_FLOAT || sqlite3_column_type(s,15+i)==SQLITE_INTEGER)
          *gains[i]=GainNumber(sqlite3_column_double(s,15+i),(i%2)!=0);
      if(const auto *fp=sqlite3_column_text(s,19)) t.fingerprint=reinterpret_cast<const char*>(fp);
      out.push_back(t);
    }
    ok=ok && rc==SQLITE_DONE;
    if(!ok) { Fail(sqlite3_errmsg(db)); out.clear(); }
    sqlite3_finalize(s);
    if(ok&&!trackIds.empty())std::sort(out.begin(),out.end(),[&](const Track &a,const Track &b) {
      return std::find(trackIds.begin(),trackIds.end(),a.id)<std::find(trackIds.begin(),trackIds.end(),b.id);
    });
    return ok;
  }
  // Albums are grouped by source and effective album artist to avoid
  // merging unrelated albums with the same name. Compilation tags win.
  bool Groups(GroupKind kind, const std::string &source, int limit, int offset,
              std::vector<Group> &out,const std::string &artist="",bool albumArtworkIds=false,
              const std::string &genre="",bool randomAlbums=false) {
    error.clear(); out.clear();
    if(!db) return Fail("catalog not open");
    if(limit<1 || limit>512 || offset<0) return Fail("invalid page");
    if(kind==GroupKind::Playlist && !SupportsPlaylists()) return Fail("scan to upgrade catalog for playlists");
    if((!genre.empty() && kind!=GroupKind::Artist && kind!=GroupKind::Album) ||
       (randomAlbums && (kind!=GroupKind::Album || offset!=0))) return Fail("invalid group filter");
    std::string sql;
    // The v6 exact-album index can count groups without fetching their paths.
    // For random pages resolve the representative only for selected groups,
    // within the same active read snapshot. Older schemas keep the old plan.
    const bool sampleProjection=kind==GroupKind::Album&&randomAlbums&&schema>=6;
    const std::string sourceFilter=source.empty()?"":"AND source=?1 ";
    switch(kind) {
      case GroupKind::Artist:
        sql="SELECT artist,'','',count(*) FROM tracks WHERE artist<>'' "+sourceFilter+
          (genre.empty()?"":"AND genre=?5 ")+
          "GROUP BY artist ORDER BY artist COLLATE NOCASE,artist LIMIT ?2 OFFSET ?3"; break;
      case GroupKind::Genre:
        sql="SELECT genre,'','',count(*) FROM tracks WHERE genre<>'' "+sourceFilter+
          "GROUP BY genre ORDER BY genre COLLATE NOCASE,genre LIMIT ?2 OFFSET ?3"; break;
      case GroupKind::Album:
        sql=std::string("SELECT album,COALESCE(NULLIF(album_artist,''),artist),source,count(*)")+
          (sampleProjection?"":",min(path)")+" FROM tracks WHERE album<>'' "+sourceFilter+"GROUP BY album,COALESCE(NULLIF(album_artist,''),artist),source "+
          ((!artist.empty() || !genre.empty()) ? std::string("HAVING MAX(CASE WHEN 1=1 ")+
            (artist.empty()?"":"AND (artist=?4 OR COALESCE(NULLIF(album_artist,''),artist)=?4) ")+
            (genre.empty()?"":"AND genre=?5 ")+"THEN 1 ELSE 0 END)=1 " : "")+
          (randomAlbums?"ORDER BY RANDOM() ":"ORDER BY album COLLATE NOCASE,album,COALESCE(NULLIF(album_artist,''),artist) COLLATE NOCASE,COALESCE(NULLIF(album_artist,''),artist),source ")+
          "LIMIT ?2 OFFSET ?3"; break;
      case GroupKind::Playlist:
        sql="SELECT name,'','',count(playlist_tracks.track_id),playlists.id FROM playlists "
          "LEFT JOIN playlist_tracks ON playlist_id=playlists.id WHERE ?1='' "
          "GROUP BY playlists.id ORDER BY name COLLATE NOCASE,name,playlists.id LIMIT ?2 OFFSET ?3"; break;
      default: return Fail("invalid group kind");
    }
    sqlite3_stmt *s=nullptr;
    if(sqlite3_prepare_v2(db,sql.c_str(),-1,&s,nullptr)!=SQLITE_OK) return Fail(sqlite3_errmsg(db));
    bool ok=sqlite3_bind_text(s,1,source.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK
      && sqlite3_bind_int(s,2,limit)==SQLITE_OK && sqlite3_bind_int(s,3,offset)==SQLITE_OK;
    if(ok && kind==GroupKind::Album && !artist.empty())ok=sqlite3_bind_text(s,4,artist.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK;
    if(ok && !genre.empty())ok=sqlite3_bind_text(s,5,genre.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK;
    // Prepare the indexed representative lookup once per page, not once per
    // album. The active group SELECT keeps both statements in one snapshot.
    sqlite3_stmt *artworkLookup=nullptr;
    if(ok && sampleProjection)
      ok=sqlite3_prepare_v2(db,"SELECT path,id FROM tracks WHERE source=?1 AND album=?2 AND "
        "COALESCE(NULLIF(album_artist,''),artist)=?3 ORDER BY path LIMIT 1",-1,&artworkLookup,nullptr)==SQLITE_OK;
    else if(ok && kind==GroupKind::Album && albumArtworkIds)
      ok=sqlite3_prepare_v2(db,"SELECT id FROM tracks WHERE source=?1 AND path=?2",-1,&artworkLookup,nullptr)==SQLITE_OK;
    int rc=SQLITE_ERROR;
    if(ok) while((rc=sqlite3_step(s))==SQLITE_ROW) {
      Group g;
      std::string *fields[]={&g.name,&g.artist,&g.source};
      for(int i=0;i<3;i++) {
        const unsigned char *v=sqlite3_column_text(s,i);
        if(v) *fields[i]=reinterpret_cast<const char*>(v);
      }
      g.count=sqlite3_column_int64(s,3);
      if(kind==GroupKind::Playlist) g.id=sqlite3_column_int64(s,4);
      if(kind==GroupKind::Album) {
        if(sampleProjection) {
          if(sqlite3_bind_text(artworkLookup,1,g.source.c_str(),-1,SQLITE_TRANSIENT)!=SQLITE_OK ||
             sqlite3_bind_text(artworkLookup,2,g.name.c_str(),-1,SQLITE_TRANSIENT)!=SQLITE_OK ||
             sqlite3_bind_text(artworkLookup,3,g.artist.c_str(),-1,SQLITE_TRANSIENT)!=SQLITE_OK ||
             sqlite3_step(artworkLookup)!=SQLITE_ROW) {
            Fail("album artwork candidate unavailable");ok=false;break;
          }
          const auto *path=sqlite3_column_text(artworkLookup,0);
          if(path)g.artworkTrack=reinterpret_cast<const char*>(path);
          if(albumArtworkIds)g.id=sqlite3_column_int64(artworkLookup,1);
          if(sqlite3_reset(artworkLookup)!=SQLITE_OK ||
             (albumArtworkIds&&(g.source.empty()||g.artworkTrack.empty()||g.id<=0))) {
            Fail("album artwork candidate unavailable");ok=false;break;
          }
        } else {
          const auto *path=sqlite3_column_text(s,4);
          if(path)g.artworkTrack=reinterpret_cast<const char*>(path);
        }
        // Opt-in ID projection for ordinary pages and legacy schemas.
        // Sampled v6 pages already have the exact representative in hand.
        if(albumArtworkIds&&!sampleProjection) {
          if(g.source.empty() || g.artworkTrack.empty() ||
             sqlite3_bind_text(artworkLookup,1,g.source.c_str(),-1,SQLITE_TRANSIENT)!=SQLITE_OK ||
             sqlite3_bind_text(artworkLookup,2,g.artworkTrack.c_str(),-1,SQLITE_TRANSIENT)!=SQLITE_OK ||
             sqlite3_step(artworkLookup)!=SQLITE_ROW ||
             (g.id=sqlite3_column_int64(artworkLookup,0))<=0 ||
             sqlite3_reset(artworkLookup)!=SQLITE_OK) {
            Fail("album artwork candidate unavailable");
            ok=false; break;
          }
        }
      }
      out.push_back(g);
    }
    ok=ok && rc==SQLITE_DONE;
    if(!ok) { if(error.empty()) Fail(sqlite3_errmsg(db)); out.clear(); }
    sqlite3_finalize(artworkLookup);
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
