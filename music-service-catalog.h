// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_SERVICE_CATALOG_H
#define VDR_MP3_MUSIC_SERVICE_CATALOG_H
#include "service.h"
#include "music-query.h"
#include "music-path.h"
#include <cstring>
#include <climits>
#include <memory>
#include <map>
namespace mp3library {
// Single catalog adapter shared by legacy main-thread broadcasts and direct
// read-only consumers. Distinct from OSD QueryWorker; no SQL on either caller.
class ServiceCatalog {
  QueryWorker reader;
  mutable std::mutex owner;
  bool direct=false;
  // Configuration-owned snapshot copied at Start; never access VDR source objects here.
  std::map<std::string,std::string> sourceRoots;
  std::uint64_t active=0;
  unsigned kind=0,limit=0;
  bool albumArtworkIds=false,albumSourceAlias=false;
  template<std::size_t N> static bool Terminated(const char (&value)[N]) {
    return std::memchr(value,0,N)!=nullptr;
  }
  template<std::size_t N> static void Copy(char (&out)[N],const std::string &in,std::uint32_t &flags) {
    if(in.size()>=N) flags|=MP3_CATALOG_TRUNCATED;
    std::size_t n=std::min(in.size(),N-1);
    // Never split a UTF-8 code point at a fixed ABI buffer boundary.
    if(n<in.size()) while(n && (static_cast<unsigned char>(in[n])&0xc0)==0x80) --n;
    std::memcpy(out,in.data(),n); out[n]=0;
  }
  void SubmitLocked(const std::string &db,MP3CatalogQueryV1 &in) {
    in.requestId=0;
    in.status=MP3_CATALOG_INVALID;
    if(db.empty()) { in.status=MP3_CATALOG_DISABLED; return; }
    if(active) { in.status=MP3_CATALOG_BUSY; return; }
    const uint32_t allowedFlags=in.kind==MP3_CATALOG_TRACKS
      ? MP3_CATALOG_EXACT_ALBUM_ARTIST|MP3_CATALOG_FAVORITES_ONLY|MP3_CATALOG_ALBUM_SOURCE_ALIAS
      : in.kind==MP3_CATALOG_ALBUMS ? MP3_CATALOG_ALBUM_ARTWORK_ID|MP3_CATALOG_ALBUM_SOURCE_ALIAS|MP3_CATALOG_RANDOM_ALBUMS : 0;
    const bool exactTrack=in.kind==MP3_CATALOG_TRACK_BY_ID || in.kind==MP3_CATALOG_TRACK_AUDIO || in.kind==MP3_CATALOG_TRACK_HISTORY;
    if(in.limit<1 || in.limit>128 || in.offset>INT_MAX-128 || (!exactTrack && in.playlistId<0) ||
       (in.flags&~allowedFlags) ||
       !Terminated(in.source) || !Terminated(in.artist) || !Terminated(in.album) ||
       !Terminated(in.albumArtist) || !Terminated(in.genre) || !Terminated(in.search)) return;
    Query q;
    switch(in.kind) {
      case MP3_CATALOG_TRACKS:
      case MP3_CATALOG_TRACK_BY_ID:
      case MP3_CATALOG_TRACK_AUDIO:
      case MP3_CATALOG_TRACK_HISTORY: q.kind=Query::Kind::Tracks; break;
      case MP3_CATALOG_ARTISTS: q.kind=Query::Kind::Artists; break;
      case MP3_CATALOG_ALBUMS: q.kind=Query::Kind::Albums; break;
      case MP3_CATALOG_GENRES: q.kind=Query::Kind::Genres; break;
      case MP3_CATALOG_PLAYLISTS: q.kind=Query::Kind::Playlists; break;
      default: return;
    }
    // Album groups also support the native artist filter. Other group
    // queries support source only; reject ignored filters.
    if(exactTrack) {
      if(in.trackId<=0 || in.limit!=1 || in.offset || in.source[0] || in.artist[0] ||
         in.album[0] || in.albumArtist[0] || in.genre[0] || in.search[0]) return;
      q.trackId=in.trackId;
    } else if(in.kind!=MP3_CATALOG_TRACKS && ((in.artist[0] && in.kind!=MP3_CATALOG_ALBUMS) || in.album[0] || in.albumArtist[0] ||
       (in.genre[0] && in.kind!=MP3_CATALOG_ALBUMS && in.kind!=MP3_CATALOG_ARTISTS) || in.search[0] || in.playlistId)) return;
    if(in.kind==MP3_CATALOG_PLAYLISTS && in.source[0]) return;
    if(in.albumArtist[0] && !(in.flags&MP3_CATALOG_EXACT_ALBUM_ARTIST)) return;
    q.source=in.source; q.artist=in.artist; q.album=in.album; q.albumArtist=in.albumArtist;
    q.genre=in.genre; q.search=in.search; q.playlistId=exactTrack?0:in.playlistId;
    q.exactAlbumArtist=(in.flags&MP3_CATALOG_EXACT_ALBUM_ARTIST)!=0;
    q.favoritesOnly=(in.flags&MP3_CATALOG_FAVORITES_ONLY)!=0;
    q.albumArtworkIds=(in.flags&MP3_CATALOG_ALBUM_ARTWORK_ID)!=0;
    const bool alias=(in.flags&MP3_CATALOG_ALBUM_SOURCE_ALIAS)!=0;
    if(alias && in.kind==MP3_CATALOG_TRACKS) {
      if(!q.exactAlbumArtist || q.album.empty() || !ValidAlbumSourceAlias(q.source)) return;
      q.opaqueAlbumSource=true;
    }
    q.randomAlbums=(in.flags&MP3_CATALOG_RANDOM_ALBUMS)!=0;
    if(q.randomAlbums && in.offset) return;
    q.limit=static_cast<int>(in.limit+(q.randomAlbums?0:1)); q.offset=static_cast<int>(in.offset);
    active=reader.Submit(db,q);
    if(!active) { in.status=MP3_CATALOG_FAILED; return; }
    kind=in.kind; limit=in.limit; albumArtworkIds=q.albumArtworkIds; albumSourceAlias=alias;
    in.requestId=active; in.status=MP3_CATALOG_ACCEPTED;
  }
  bool TakeLocked(MP3CatalogResultV1 &out,std::vector<MP3CatalogRowV1> &rows) {
    if(!active) return false;
    QueryResult result;
    if(!reader.Take(active,result)) return false;
    out={}; out.size=sizeof(out); out.requestId=active; out.kind=kind;
    active=0;
    out.status=result.ok?MP3_CATALOG_ACCEPTED:MP3_CATALOG_FAILED;
    if(result.supportsFavorites) out.flags|=MP3_CATALOG_SUPPORTS_FAVORITES;
    if(result.supportsPlaylists) out.flags|=MP3_CATALOG_SUPPORTS_PLAYLISTS;
    Copy(out.error,result.error,out.flags);
    const bool historyKind=kind==MP3_CATALOG_TRACK_HISTORY || kind==MP3_CATALOG_TRACK_HISTORY_BATCH;
    const bool tracks=kind==MP3_CATALOG_TRACKS || kind==MP3_CATALOG_TRACK_BY_ID || kind==MP3_CATALOG_TRACK_AUDIO || historyKind;
    const auto available=tracks?result.tracks.size():result.groups.size();
    if(available>limit) out.flags|=MP3_CATALOG_MORE;
    rows.clear(); rows.resize(std::min<std::size_t>(available,limit));
    for(std::size_t i=0;i<rows.size();++i) {
      auto &row=rows[i];
      if(tracks) {
        const auto &t=result.tracks[i];
        row.id=t.id; row.durationMs=t.durationMs; row.favorite=t.favorite;
        row.disc=t.disc; row.number=t.number; row.year=t.year;
        if(!historyKind) {
          Copy(row.source,t.source,row.flags); Copy(row.path,t.path,row.flags);
        }
        if(kind==MP3_CATALOG_TRACK_AUDIO) {
          // Reuse the native catalog's validated ReplayGain/R128 values.
          const auto &gain=t.replayGain;
          row.durationMs=row.count=0; row.disc=row.number=0;
          if(gain.trackGain.valid) { row.flags|=MP3_CATALOG_TRACK_GAIN; row.disc=std::lround(gain.trackGain.value*1000); }
          if(gain.albumGain.valid) { row.flags|=MP3_CATALOG_ALBUM_GAIN; row.number=std::lround(gain.albumGain.value*1000); }
          if(gain.trackPeak.valid) { row.durationMs=std::llround(gain.trackPeak.value*1000000); if(row.durationMs>0) row.flags|=MP3_CATALOG_TRACK_PEAK; }
          if(gain.albumPeak.valid) { row.count=std::llround(gain.albumPeak.value*1000000); if(row.count>0) row.flags|=MP3_CATALOG_ALBUM_PEAK; }
        }
        if(kind==MP3_CATALOG_TRACK_BY_ID || kind==MP3_CATALOG_TRACK_AUDIO) {
          std::string dir,name;
          if(t.source.empty() || t.source.size()>=sizeof(row.source) || t.source.find('\0')!=std::string::npos ||
             t.path.size()>=sizeof(row.path) || t.path.find('\0')!=std::string::npos ||
             !SplitTrackPath(t.path,dir,name)) { row.source[0]=0; row.path[0]=0; }
        }
        Copy(row.title,t.title,row.flags); Copy(row.artist,t.artist,row.flags);
        Copy(row.album,t.album,row.flags);
        if(historyKind) {
          const auto& effectiveArtist=t.albumArtist.empty()?t.artist:t.albumArtist;
          Copy(row.albumArtist,effectiveArtist,row.flags);
          // Identity comes from the same native group key as Albums. Do
          // not expose a path or manufacture an identity from truncations.
          if(!t.source.empty() && t.source.find('\0')==std::string::npos &&
             !t.album.empty() && t.album.find('\0')==std::string::npos &&
             effectiveArtist.find('\0')==std::string::npos &&
             !(row.flags&MP3_CATALOG_TRUNCATED)) {
            Copy(row.source,AlbumSourceAlias(t.source),row.flags);
            row.flags|=MP3_CATALOG_ALBUM_SOURCE_ALIAS;
          }
        } else Copy(row.albumArtist,t.albumArtist,row.flags);
        Copy(row.genre,t.genre,row.flags);
      } else {
        const auto &g=result.groups[i]; row.id=g.id; row.count=g.count;
        if(kind==MP3_CATALOG_ALBUMS && albumArtworkIds) row.flags|=MP3_CATALOG_ALBUM_ARTWORK_ID;
        Copy(row.title,g.name,row.flags);
        Copy(row.albumArtist,g.artist,row.flags);
        if(kind==MP3_CATALOG_ALBUMS && albumSourceAlias) {
          Copy(row.source,AlbumSourceAlias(g.source),row.flags);
          // A truncated title/artist cannot identify the original album.
          // The unrelated cover path is copied only after this decision.
          if(!g.source.empty() && !(row.flags&MP3_CATALOG_TRUNCATED))
            row.flags|=MP3_CATALOG_ALBUM_SOURCE_ALIAS;
        } else Copy(row.source,g.source,row.flags);
        Copy(row.path,g.artworkTrack,row.flags);
      }
      out.flags|=row.flags;
    }
    out.count=static_cast<std::uint32_t>(rows.size()); out.rows=rows.empty()?nullptr:rows.data();
    return true;
  }
public:
  void SetSources(std::map<std::string,std::string> roots) {
    std::lock_guard<std::mutex> lock(owner);
    sourceRoots=std::move(roots);
  }
  bool Busy() const { std::lock_guard<std::mutex> lock(owner); return active!=0; }
  bool HasCompletion() const { return reader.HasCompletion(); }
  void Submit(const std::string &db,MP3CatalogQueryV1 &in) {
    std::unique_lock<std::mutex> lock(owner,std::try_to_lock);
    if(!lock.owns_lock()) { in.requestId=0; in.status=MP3_CATALOG_BUSY; return; }
    SubmitLocked(db,in);
    if(in.requestId) direct=false;
  }
  bool Take(MP3CatalogResultV1 &out,std::vector<MP3CatalogRowV1> &rows) {
    std::unique_lock<std::mutex> lock(owner,std::try_to_lock);
    return lock.owns_lock() && !direct && TakeLocked(out,rows);
  }
  void SubmitDirect(const std::string &db,MP3CatalogQueryV1 &in) {
    in.requestId=0; in.status=MP3_CATALOG_INVALID;
    if(in.limit>12 || !((in.kind>=MP3_CATALOG_TRACKS && in.kind<=MP3_CATALOG_PLAYLISTS) ||
                        in.kind==MP3_CATALOG_TRACK_HISTORY)) return;
    std::unique_lock<std::mutex> lock(owner,std::try_to_lock);
    if(!lock.owns_lock()) { in.status=MP3_CATALOG_BUSY; return; }
    SubmitLocked(db,in);
    if(in.requestId) direct=true;
  }
  // Separate opt-in service: the metadata-only direct submit remains unchanged.
  void SubmitSourceDirect(const std::string &db,MP3CatalogQueryV1 &in) {
    in.requestId=0; in.status=MP3_CATALOG_INVALID;
    if(in.limit!=1 || (in.kind!=MP3_CATALOG_TRACK_BY_ID && in.kind!=MP3_CATALOG_TRACK_AUDIO)) return;
    std::unique_lock<std::mutex> lock(owner,std::try_to_lock);
    if(!lock.owns_lock()) { in.status=MP3_CATALOG_BUSY; return; }
    SubmitLocked(db,in);
    if(in.requestId) direct=true;
  }
  void SubmitHistoryDirect(const std::string &db,MP3CatalogHistoryBatchV1 &in) {
    in.requestId=0;in.status=MP3_CATALOG_INVALID;
    if(!in.count||in.count>12)return;
    Query q;q.limit=static_cast<int>(in.count);
    for(unsigned i=0;i<in.count;++i) {
      const auto id=in.trackIds[i];
      if(id<=0||std::find(q.trackIds.begin(),q.trackIds.end(),id)!=q.trackIds.end())return;
      q.trackIds.push_back(id);
    }
    std::unique_lock<std::mutex> lock(owner,std::try_to_lock);
    if(!lock.owns_lock()||active){in.status=MP3_CATALOG_BUSY;return;}
    if(db.empty()){in.status=MP3_CATALOG_DISABLED;return;}
    active=reader.Submit(db,q);
    if(!active){in.status=MP3_CATALOG_FAILED;return;}
    direct=true;kind=MP3_CATALOG_TRACK_HISTORY_BATCH;limit=in.count;
    albumArtworkIds=albumSourceAlias=false;
    in.requestId=active;in.status=MP3_CATALOG_ACCEPTED;
  }
  void TakeDirect(MP3CatalogReadTakeV1 &out) {
    out.ready=0;
    if(!out.rows || out.capacity<12 || !out.requestId) { out.ready=2; return; }
    std::unique_lock<std::mutex> lock(owner,std::try_to_lock);
    if(!lock.owns_lock()) return;
    if(!direct || active!=out.requestId) { out.ready=2; return; }
    if(!reader.HasCompletion()) return;
    std::vector<MP3CatalogRowV1> rows;
    if(!TakeLocked(out.result,rows)) return;
    direct=false;
    if(out.result.kind==MP3_CATALOG_TRACK_BY_ID || out.result.kind==MP3_CATALOG_TRACK_AUDIO) {
      for(auto &row:rows) {
        const auto root=sourceRoots.find(row.source);
        if(row.source[0] && row.path[0] && root!=sourceRoots.end() &&
           !root->second.empty() && root->second.front()=='/' &&
           root->second.size()<sizeof(row.source) && root->second.find('\0')==std::string::npos) {
          std::memcpy(row.source,root->second.c_str(),root->second.size()+1);
          row.flags|=MP3_CATALOG_LOCAL_SOURCE;
          out.result.flags|=MP3_CATALOG_LOCAL_SOURCE;
        } else {
          row.source[0]=0; row.path[0]=0;
        }
      }
    }
    if(rows.size()>out.capacity) { out.ready=2; return; }
    std::copy(rows.begin(),rows.end(),out.rows);
    out.result.rows=rows.empty()?nullptr:out.rows;
    out.ready=1;
  }
  // The direct caller is a socket worker, never the VDR owner thread.
  void CancelDirect(std::uint64_t id) {
    std::lock_guard<std::mutex> lock(owner);
    if(direct && id && active==id) { reader.Cancel(id); active=0; direct=false; }
  }
  void Stop() {
    std::lock_guard<std::mutex> lock(owner);
    reader.Stop(); active=0; direct=false;
  }
};
}
#endif
