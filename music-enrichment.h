// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_ENRICHMENT_H
#define VDR_MP3_MUSIC_ENRICHMENT_H
#include "music-album-match.h"
#include "music-release-metadata.h"
#include <sqlite3.h>

namespace mp3library {
// Local-only identity. This key is not a provider query or a MusicBrainz ID.
// Use the catalog's exact album group (source, effective album artist, title).
struct EnrichmentKey {
  std::string source, artist, album;
};
enum class AssignmentKind { Automatic=1, Manual=2 };
enum class AssignmentStatus { Missing, Found, Stale, Error };
struct AlbumAssignment {
  std::string releaseMbid;
  AssignmentKind kind=AssignmentKind::Automatic;
  int score=0;
  std::int64_t updated=0;
};
constexpr std::size_t MaxAlbumSignature=256*1024;

// Exact, versioned, length-prefixed local evidence; never sent to providers.
// Order-independent for tracks with distinct disc/track positions. Changes
// in local tags invalidate a saved assignment instead of silently reusing it.
inline std::string AlbumEvidenceSignature(const AlbumMatchData &album) {
  if(album.tracks.size()>4096) return "";
  std::string key="v1:";
  auto field=[&](const std::string &s) {
    if(s.size()>MaxAlbumSignature || key.size()>MaxAlbumSignature-s.size()) return false;
    key+=std::to_string(s.size())+":"+s;
    return key.size()<=MaxAlbumSignature;
  };
  auto number=[&](std::int64_t n){return field(std::to_string(n));};
  if(!field(album.title)||!field(album.albumArtist)||!field(album.releaseMbid)||
     !number(album.year)||!number(album.discCount)||!number(album.trackCount)) return "";
  // Preserve legacy standalone signatures; native assignments include scan identity.
  if(!album.localEvidence.empty() && !field(album.localEvidence)) return "";
  std::vector<const AlbumMatchTrack*> tracks;
  for(const auto &t:album.tracks) tracks.push_back(&t);
  std::sort(tracks.begin(),tracks.end(),[](const AlbumMatchTrack *a,const AlbumMatchTrack *b){
    if(a->disc!=b->disc) return a->disc<b->disc;
    if(a->number!=b->number) return a->number<b->number;
    if(a->title!=b->title) return a->title<b->title;
    if(a->artist!=b->artist) return a->artist<b->artist;
    return a->durationMs<b->durationMs;
  });
  for(const auto *t:tracks)
    if(!number(t->disc)||!number(t->number)||!field(t->title)||!field(t->artist)||!number(t->durationMs)) return "";
  return key;
}
class EnrichmentStore {
  sqlite3 *db=nullptr;
  bool ready=false;
  int schema=0;
  struct Statement {
    sqlite3_stmt *s=nullptr;
    ~Statement(){sqlite3_finalize(s);}
    bool Prepare(sqlite3 *db,const char *sql){return sqlite3_prepare_v2(db,sql,-1,&s,nullptr)==SQLITE_OK;}
    bool Text(int i,const std::string &v){return sqlite3_bind_text(s,i,v.data(),static_cast<int>(v.size()),SQLITE_TRANSIENT)==SQLITE_OK;}
    bool Int(int i,std::int64_t v){return sqlite3_bind_int64(s,i,v)==SQLITE_OK;}
    bool Key(const EnrichmentKey &k){return Text(1,k.source)&&Text(2,k.artist)&&Text(3,k.album);}
    bool Done(){return sqlite3_step(s)==SQLITE_DONE;}
  };
  static bool ValidText(const std::string &v,std::size_t max){return !v.empty()&&v.size()<=max&&v.find('\0')==std::string::npos;}
  static bool ValidKey(const EnrichmentKey &k){return ValidText(k.source,4096)&&ValidText(k.artist,4096)&&ValidText(k.album,4096);}
  bool Exec(const char *s){return sqlite3_exec(db,s,nullptr,nullptr,nullptr)==SQLITE_OK;}
  bool Scalar(const char *sql,int &n){
    Statement s;
    if(!s.Prepare(db,sql)||sqlite3_step(s.s)!=SQLITE_ROW)return false;
    n=sqlite3_column_int(s.s,0);return true;
  }
  static std::string ColumnText(sqlite3_stmt *s,int i,std::size_t max){
    const int n=sqlite3_column_bytes(s,i);
    const auto *v=sqlite3_column_text(s,i);
    if(!v||n<=0||static_cast<std::size_t>(n)>max)return "";
    return std::string(reinterpret_cast<const char*>(v),static_cast<std::size_t>(n));
  }
  bool Put(const EnrichmentKey &key,const std::string &signature,const std::string &release,
           AssignmentKind kind,int score,std::int64_t now){
    const auto id=NormalizeReleaseMbid(release);
    if(!ready||!ValidKey(key)||!ValidText(signature,MaxAlbumSignature)||id.empty()||
       now<0||score<0||score>100)return false;
    Statement s;
    // Never replace a manual decision implicitly, even if its evidence is stale.
    // An explicit manual correction may replace any previous assignment.
    return s.Prepare(db,"INSERT INTO album_assignment_v1 VALUES(?1,?2,?3,?4,?5,?6,?7,?8) "
      "ON CONFLICT(source,artist,album) DO UPDATE SET evidence=excluded.evidence,mbid=excluded.mbid,"
      "kind=excluded.kind,score=excluded.score,updated=excluded.updated "
      "WHERE album_assignment_v1.kind=1 OR excluded.kind=2") &&
      s.Key(key)&&s.Text(4,signature)&&s.Text(5,id)&&s.Int(6,static_cast<int>(kind))&&
      s.Int(7,score)&&s.Int(8,now)&&s.Done()&&sqlite3_changes(db)==1;
  }
public:
  EnrichmentStore()=default;
  ~EnrichmentStore(){if(db)sqlite3_close(db);}
  EnrichmentStore(const EnrichmentStore&)=delete;
  EnrichmentStore& operator=(const EnrichmentStore&)=delete;
  // Single worker ownership. Never use this DB on an OSD/audio thread.
  bool Open(const std::string &path){
    if(db||path.empty())return false;
    if(sqlite3_open_v2(path.c_str(),&db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_PRIVATECACHE,nullptr)!=SQLITE_OK)return false;
    if(sqlite3_busy_timeout(db,100)!=SQLITE_OK||!Exec("BEGIN IMMEDIATE"))return false;
    int id=0,version=0,objects=0;
    constexpr int applicationId=0x4d503345; // MP3E, separate from catalog/cover DB.
    bool ok=Scalar("PRAGMA application_id",id)&&Scalar("PRAGMA user_version",version);
    if(ok && id==0 && version==0){
      ok=Scalar("SELECT count(*) FROM sqlite_master WHERE name NOT LIKE 'sqlite_%'",objects)&&objects==0;
      if(ok)ok=Exec("CREATE TABLE album_assignment_v1(source TEXT NOT NULL,artist TEXT NOT NULL,album TEXT NOT NULL,"
        "evidence TEXT NOT NULL,mbid TEXT NOT NULL,kind INTEGER NOT NULL CHECK(kind IN(1,2)),"
        "score INTEGER NOT NULL CHECK(score BETWEEN 0 AND 100),updated INTEGER NOT NULL,"
        "PRIMARY KEY(source,artist,album)) WITHOUT ROWID; PRAGMA application_id=1297101637; PRAGMA user_version=1");
    }else if(ok)ok=id==applicationId&&(version==1||version==2);
    if(ok&&version<2)ok=Exec("CREATE TABLE release_metadata_v2(mbid TEXT PRIMARY KEY,release_group TEXT NOT NULL,"
      "title TEXT NOT NULL,artist TEXT NOT NULL,release_date TEXT NOT NULL,first_date TEXT NOT NULL,"
      "country TEXT NOT NULL,primary_type TEXT NOT NULL,labels TEXT NOT NULL,artist_ids TEXT NOT NULL,"
      "discs INTEGER NOT NULL,tracks INTEGER NOT NULL,fetched INTEGER NOT NULL) WITHOUT ROWID; PRAGMA user_version=2");
    if(!ok||!Exec("COMMIT")){Exec("ROLLBACK");return false;}
    // Reject a missing/incompatible table rather than silently repairing it.
    Statement probe;
    ready=probe.Prepare(db,"SELECT source,artist,album,evidence,mbid,kind,score,updated FROM album_assignment_v1 LIMIT 0");
    // Bound disk growth without silently evicting user decisions. SQLite
    // journal/free space can add overhead; storage exhaustion is an error.
    ready=ready&&Exec("PRAGMA journal_mode=DELETE; PRAGMA max_page_count=32768");
    if(ready)schema=2;
    return ready;
  }
  // Artwork consumers never initialize or migrate the assignment database.
  bool OpenReadOnly(const std::string &path){
    if(db||path.empty())return false;
    if(sqlite3_open_v2(path.c_str(),&db,SQLITE_OPEN_READONLY|SQLITE_OPEN_PRIVATECACHE,nullptr)!=SQLITE_OK)return false;
    int id=0,version=0;
    if(sqlite3_busy_timeout(db,100)!=SQLITE_OK ||
       !Scalar("PRAGMA application_id",id)||!Scalar("PRAGMA user_version",version)||
       id!=0x4d503345||(version!=1&&version!=2))return false;
    Statement probe;
    ready=probe.Prepare(db,"SELECT source,artist,album,evidence,mbid,kind,score,updated FROM album_assignment_v1 LIMIT 0");
    if(ready)schema=version;
    return ready;
  }
  AssignmentStatus Get(const EnrichmentKey &key,const std::string &signature,AlbumAssignment &out){
    out=AlbumAssignment();
    if(!ready||!ValidKey(key)||!ValidText(signature,MaxAlbumSignature))return AssignmentStatus::Error;
    Statement s;
    if(!s.Prepare(db,"SELECT evidence,mbid,kind,score,updated FROM album_assignment_v1 WHERE source=?1 AND artist=?2 AND album=?3")||!s.Key(key))
      return AssignmentStatus::Error;
    const int step=sqlite3_step(s.s);
    if(step==SQLITE_DONE)return AssignmentStatus::Missing;
    if(step!=SQLITE_ROW)return AssignmentStatus::Error;
    const auto evidence=ColumnText(s.s,0,MaxAlbumSignature),mbid=NormalizeReleaseMbid(ColumnText(s.s,1,36));
    const int kind=sqlite3_column_int(s.s,2),score=sqlite3_column_int(s.s,3);
    const auto updated=sqlite3_column_int64(s.s,4);
    if(evidence.empty()||mbid.empty()||(kind!=1&&kind!=2)||score<0||score>100||updated<0)return AssignmentStatus::Error;
    out.releaseMbid=mbid;out.kind=static_cast<AssignmentKind>(kind);out.score=score;out.updated=updated;
    return evidence==signature?AssignmentStatus::Found:AssignmentStatus::Stale;
  }
  // Supplemental provider records are independent of local assignments.
  // Missing fields remain empty; no fallback guesses are written to local tags.
  bool PutReleaseMetadata(const ReleaseMetadata &m){
    const auto id=NormalizeReleaseMbid(m.releaseMbid);
    if(!ready||schema!=2||id.empty()||m.fetched<0||m.discCount<0||m.discCount>4096||
       m.trackCount<0||m.trackCount>4096||m.discCount>m.trackCount)return false;
    if(!m.releaseGroupMbid.empty()&&NormalizeReleaseMbid(m.releaseGroupMbid)!=m.releaseGroupMbid)return false;
    const std::string *fields[]={&m.releaseGroupMbid,&m.title,&m.artist,&m.releaseDate,
      &m.firstReleaseDate,&m.country,&m.primaryType,&m.labels,&m.artistMbids};
    for(const auto *field:fields)if(field->size()>4096||field->find('\0')!=std::string::npos)return false;
    if(m.title.empty()||m.artist.empty())return false;
    Statement s;
    bool ok=s.Prepare(db,"INSERT INTO release_metadata_v2 VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13) "
      "ON CONFLICT(mbid) DO UPDATE SET release_group=excluded.release_group,title=excluded.title,artist=excluded.artist,"
      "release_date=excluded.release_date,first_date=excluded.first_date,country=excluded.country,"
      "primary_type=excluded.primary_type,labels=excluded.labels,artist_ids=excluded.artist_ids,"
      "discs=excluded.discs,tracks=excluded.tracks,fetched=excluded.fetched "
      "WHERE excluded.fetched>=release_metadata_v2.fetched")&&s.Text(1,id);
    for(int i=0;i<9&&ok;++i)ok=s.Text(i+2,*fields[i]);
    return ok&&s.Int(11,m.discCount)&&s.Int(12,m.trackCount)&&s.Int(13,m.fetched)&&s.Done();
  }
  bool GetReleaseMetadata(const std::string &release,ReleaseMetadata &out){
    out=ReleaseMetadata();
    const auto id=NormalizeReleaseMbid(release);
    if(!ready||schema!=2||id.empty())return false;
    Statement s;
    if(!s.Prepare(db,"SELECT release_group,title,artist,release_date,first_date,country,primary_type,labels,artist_ids,"
       "discs,tracks,fetched FROM release_metadata_v2 WHERE mbid=?1")||!s.Text(1,id)||sqlite3_step(s.s)!=SQLITE_ROW)return false;
    ReleaseMetadata m;m.releaseMbid=id;
    std::string *fields[]={&m.releaseGroupMbid,&m.title,&m.artist,&m.releaseDate,
      &m.firstReleaseDate,&m.country,&m.primaryType,&m.labels,&m.artistMbids};
    for(int i=0;i<9;++i)*fields[i]=ColumnText(s.s,i,4096);
    m.discCount=sqlite3_column_int(s.s,9);m.trackCount=sqlite3_column_int(s.s,10);m.fetched=sqlite3_column_int64(s.s,11);
    if(m.title.empty()||m.artist.empty()||m.discCount<0||m.trackCount<m.discCount||
       m.trackCount>4096||m.fetched<0||
       (!m.releaseGroupMbid.empty()&&NormalizeReleaseMbid(m.releaseGroupMbid)!=m.releaseGroupMbid))return false;
    out=std::move(m);return true;
  }
  bool PutAutomatic(const EnrichmentKey &key,const std::string &signature,const AlbumMatchResult &match,std::int64_t now){
    if(match.status!=AlbumMatchStatus::Exact||match.candidates.size()!=1||!match.candidates[0].verified||
       match.releaseMbid!=match.candidates[0].releaseMbid)return false;
    return Put(key,signature,match.releaseMbid,AssignmentKind::Automatic,match.candidates[0].score,now);
  }
  bool PutManual(const EnrichmentKey &key,const std::string &signature,const std::string &release,std::int64_t now){
    return Put(key,signature,release,AssignmentKind::Manual,0,now);
  }
  // Compare the observed decision before deleting. A changed row must
  // never be removed by an older confirmation dialog.
  bool RemoveObserved(const EnrichmentKey &key,const AlbumAssignment &expected){
    if(!ready||!ValidKey(key)||NormalizeReleaseMbid(expected.releaseMbid)!=expected.releaseMbid||
       expected.releaseMbid.empty())return false;
    Statement s;
    return s.Prepare(db,"DELETE FROM album_assignment_v1 WHERE source=?1 AND artist=?2 AND album=?3 "
      "AND mbid=?4 AND kind=?5 AND score=?6 AND updated=?7")&&s.Key(key)&&
      s.Text(4,expected.releaseMbid)&&s.Int(5,static_cast<int>(expected.kind))&&
      s.Int(6,expected.score)&&s.Int(7,expected.updated)&&s.Done()&&sqlite3_changes(db)==1;
  }
  bool Remove(const EnrichmentKey &key){
    if(!ready||!ValidKey(key))return false;
    Statement s;
    return s.Prepare(db,"DELETE FROM album_assignment_v1 WHERE source=?1 AND artist=?2 AND album=?3")&&s.Key(key)&&s.Done();
  }
};
}
#endif
