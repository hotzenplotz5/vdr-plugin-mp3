// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_ONLINE_CACHE_H
#define VDR_MP3_MUSIC_ONLINE_CACHE_H
#include "music-online-id.h"
#include "music-artwork.h"
#include <sqlite3.h>
#include <cstdint>
#include <ctime>

namespace mp3library {
enum class OnlineCoverStatus { Miss, Found, NotFound, Retry, Cancelled };
constexpr std::int64_t OnlineCoverPositiveTtl=30*24*60*60;
constexpr std::int64_t OnlineCoverNegativeTtl=24*60*60;

// Dedicated local, disposable cache, NOT the music catalog. Single owner
// worker; no OSD or player thread access. One versioned provider/size per DB.
class OnlineCoverCache {
  sqlite3 *db=nullptr;
  bool ready=false;
  std::int64_t budget, entries;
  struct Statement {
    sqlite3_stmt *s=nullptr;
    ~Statement(){sqlite3_finalize(s);}
    bool Prepare(sqlite3 *db,const char *sql){return sqlite3_prepare_v2(db,sql,-1,&s,nullptr)==SQLITE_OK;}
    bool Text(int n,const std::string &v){return sqlite3_bind_text(s,n,v.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK;}
    bool Int(int n,std::int64_t v){return sqlite3_bind_int64(s,n,v)==SQLITE_OK;}
    bool Done(){return sqlite3_step(s)==SQLITE_DONE;}
  };
  bool Exec(const char *sql){return sqlite3_exec(db,sql,nullptr,nullptr,nullptr)==SQLITE_OK;}
  bool Trim(std::int64_t now,std::int64_t extraBytes) {
    Statement expired;
    if(!expired.Prepare(db,"DELETE FROM caa_front500_v1 WHERE expires<=?1") || !expired.Int(1,now) || !expired.Done()) return false;
    for(;;) {
      std::int64_t count=0, bytes=0;
      {
        Statement total;
        if(!total.Prepare(db,"SELECT count(*),coalesce(sum(length(image)),0) FROM caa_front500_v1") || sqlite3_step(total.s)!=SQLITE_ROW) return false;
        count=sqlite3_column_int64(total.s,0); bytes=sqlite3_column_int64(total.s,1);
      }
      if(count<entries && bytes<=budget-extraBytes) return true;
      if(!count || !Exec("DELETE FROM caa_front500_v1 WHERE mbid=(SELECT mbid FROM caa_front500_v1 ORDER BY accessed,mbid LIMIT 1)")) return false;
    }
  }
public:
  explicit OnlineCoverCache(std::int64_t bytes=64*1024*1024,std::int64_t count=512):budget(bytes),entries(count){}
  ~OnlineCoverCache(){if(db) sqlite3_close(db);}
  OnlineCoverCache(const OnlineCoverCache&)=delete;
  OnlineCoverCache& operator=(const OnlineCoverCache&)=delete;
  bool Open(const std::string &path) {
    if(db || budget<=0 || budget>64*1024*1024 || entries<=0 || entries>512 || path.empty()) return false;
    if(sqlite3_open_v2(path.c_str(),&db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_PRIVATECACHE,nullptr)!=SQLITE_OK) return false;
    if(sqlite3_busy_timeout(db,100)!=SQLITE_OK || !Exec("BEGIN IMMEDIATE")) return false;
    // Never initialize a catalog or another application's SQLite database
    // accidentally. Reserve the application ID before creating cache data.
    constexpr int applicationId=0x4d503343; // MP3C
    bool ok=false;
    {
      Statement id;
      if(id.Prepare(db,"PRAGMA application_id") && sqlite3_step(id.s)==SQLITE_ROW) {
        const int value=sqlite3_column_int(id.s,0);
        if(value==applicationId) ok=true;
        else if(value==0) {
          Statement tables;
          ok=tables.Prepare(db,"SELECT count(*) FROM sqlite_master WHERE name NOT LIKE 'sqlite_%'") &&
            sqlite3_step(tables.s)==SQLITE_ROW && sqlite3_column_int(tables.s,0)==0;
        }
      }
    }
    if(ok) ok=Exec("PRAGMA application_id=1297101635; CREATE TABLE IF NOT EXISTS caa_front500_v1(mbid TEXT PRIMARY KEY, image BLOB, expires INTEGER NOT NULL, accessed INTEGER NOT NULL) WITHOUT ROWID");
    if(!ok || !Exec("COMMIT")) {Exec("ROLLBACK"); return false;}
    // Default rollback journal, bounded database (including free pages and
    // metadata); journal is transient and may occupy additional disk space.
    ready=Exec("PRAGMA journal_mode=DELETE; PRAGMA max_page_count=20000;");
    return ready;
  }
  // Explicit maintenance: never create a file or touch another DB schema.
  // Delete only cache rows (including negative entries); retain reusable pages.
  static bool ClearExisting(const std::string &path) {
    if(path.empty())return false;
    OnlineCoverCache cache;
    if(sqlite3_open_v2(path.c_str(),&cache.db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_PRIVATECACHE,nullptr)!=SQLITE_OK)return false;
    if(sqlite3_busy_timeout(cache.db,100)!=SQLITE_OK||!cache.Exec("BEGIN IMMEDIATE"))return false;
    bool ok=false;
    {
      Statement id;
      ok=id.Prepare(cache.db,"PRAGMA application_id")&&sqlite3_step(id.s)==SQLITE_ROW&&
        sqlite3_column_int(id.s,0)==0x4d503343;
    }
    if(ok)ok=cache.Exec("DELETE FROM caa_front500_v1");
    if(ok&&cache.Exec("COMMIT"))return true;
    cache.Exec("ROLLBACK");return false;
  }
  OnlineCoverStatus Get(const std::string &mbid,Artwork &out,std::int64_t now) {
    out=Artwork();
    const auto id=NormalizeReleaseMbid(mbid);
    if(!ready || id.empty() || now<0) return OnlineCoverStatus::Miss;
    OnlineCoverStatus result=OnlineCoverStatus::Miss;
    {
      Statement q;
      if(!q.Prepare(db,"SELECT image FROM caa_front500_v1 WHERE mbid=?1 AND expires>?2") || !q.Text(1,id) || !q.Int(2,now) || sqlite3_step(q.s)!=SQLITE_ROW) return result;
      if(sqlite3_column_type(q.s,0)==SQLITE_NULL) result=OnlineCoverStatus::NotFound;
      else {
        const int size=sqlite3_column_bytes(q.s,0);
        if(size>0 && size<=budget && StoreArtwork(out,ArtworkOrigin::OnlineCover,static_cast<const unsigned char *>(sqlite3_column_blob(q.s,0)),static_cast<std::size_t>(size))) result=OnlineCoverStatus::Found;
      }
    }
    if(result!=OnlineCoverStatus::Miss) {
      Statement touch;
      if(touch.Prepare(db,"UPDATE caa_front500_v1 SET accessed=?2 WHERE mbid=?1") && touch.Text(1,id) && touch.Int(2,now)) touch.Done();
    }
    return result;
  }
  bool Put(const std::string &mbid,OnlineCoverStatus status,const Artwork &art,std::int64_t now) {
    const auto id=NormalizeReleaseMbid(mbid);
    if(!ready || id.empty() || now<0 || now>INT64_MAX-OnlineCoverPositiveTtl ||
       (status!=OnlineCoverStatus::Found && status!=OnlineCoverStatus::NotFound)) return false;
    const bool found=status==OnlineCoverStatus::Found;
    const auto size=found?art.bytes.size():0;
    if(found && (!size || size>MaxArtworkBytes || size>static_cast<std::size_t>(budget) || !ArtworkMime(art.bytes.data(),size))) return false;
    if(!Exec("BEGIN IMMEDIATE")) return false;
    bool ok=false;
    {
      Statement del;
      ok=del.Prepare(db,"DELETE FROM caa_front500_v1 WHERE mbid=?1") && del.Text(1,id) && del.Done();
    }
    if(ok) ok=Trim(now,static_cast<std::int64_t>(size));
    if(ok) {
      Statement put;
      ok=put.Prepare(db,"INSERT INTO caa_front500_v1 VALUES(?1,?2,?3,?4)") && put.Text(1,id) &&
        (found?sqlite3_bind_blob(put.s,2,art.bytes.data(),static_cast<int>(size),SQLITE_TRANSIENT):sqlite3_bind_null(put.s,2))==SQLITE_OK &&
        put.Int(3,now+(found?OnlineCoverPositiveTtl:OnlineCoverNegativeTtl)) && put.Int(4,now) && put.Done();
    }
    if(ok && Exec("COMMIT")) return true;
    Exec("ROLLBACK");
    return false;
  }
};
}
#endif
