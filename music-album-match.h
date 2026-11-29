// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_ALBUM_MATCH_H
#define VDR_MP3_MUSIC_ALBUM_MATCH_H

#include "music-fold.h"
#include "music-online-id.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace mp3library {
// Pure matching input: no source paths, file names or provider I/O.
struct AlbumMatchTrack {
  int disc=0, number=0;
  std::string title, artist;
  std::int64_t durationMs=0;
};
struct AlbumMatchData {
  std::string title, albumArtist, releaseMbid;
  std::string localEvidence; // local-only filesystem evidence, never transmitted
  int year=0, discCount=0, trackCount=0;
  std::vector<AlbumMatchTrack> tracks;
};
enum class AlbumMatchStatus { NoMatch, Probable, Ambiguous, Exact, Tagged };
struct AlbumMatchCandidate {
  std::string releaseMbid;
  int score=0;
  bool verified=false;
};
struct AlbumMatchResult {
  AlbumMatchStatus status=AlbumMatchStatus::NoMatch;
  std::string releaseMbid; // Only populated for Exact or Tagged.
  std::vector<AlbumMatchCandidate> candidates;
};

inline std::string AlbumMatchFold(const std::string &text) {
  // Normalize ASCII whitespace without stripping meaningful punctuation.
  std::string result;
  bool gap=false;
  for(char ch:FoldSearch(text)) {
    if(ch==' ' || ch=='\t' || ch=='\r' || ch=='\n') { gap=!result.empty(); continue; }
    if(gap) result+=' ';
    gap=false;
    result+=ch;
  }
  return result;
}
inline bool AlbumMatchEqual(const std::string &a,const std::string &b) {
  const auto key=AlbumMatchFold(a);
  return !key.empty() && key==AlbumMatchFold(b);
}
using AlbumTrackPosition=std::pair<int,int>;
using AlbumTrackMap=std::map<AlbumTrackPosition,const AlbumMatchTrack*>;
inline bool AlbumMatchLayout(const AlbumMatchData &album,AlbumTrackMap &positions) {
  if(album.trackCount<=0 || album.trackCount>4096 || album.discCount<=0 ||
     album.discCount>album.trackCount || album.tracks.size()!=static_cast<std::size_t>(album.trackCount)) return false;
  std::map<int,int> counts;
  for(const auto &t:album.tracks) {
    if(t.disc<=0 || t.disc>album.discCount || t.number<=0 || t.number>album.trackCount ||
       AlbumMatchFold(t.title).empty() || !positions.emplace(AlbumTrackPosition(t.disc,t.number),&t).second) return false;
    ++counts[t.disc];
  }
  if(counts.size()!=static_cast<std::size_t>(album.discCount)) return false;
  for(const auto &p:positions) if(p.first.second>counts[p.first.first]) return false;
  return true;
}

// Only complete, consistent track layouts may auto-match. Year and duration
// are supporting evidence, never sufficient to distinguish identical editions.
// An incomplete result page or uninspected plausible edition prevents auto-selection.
inline AlbumMatchResult MatchAlbum(const AlbumMatchData &local,
    const std::vector<AlbumMatchData> &releases,bool completeResultSet) {
  AlbumMatchResult result;
  const auto tag=NormalizeReleaseMbid(local.releaseMbid);
  if(!tag.empty()) {
    result.status=AlbumMatchStatus::Tagged; result.releaseMbid=tag; return result;
  }
  if(AlbumMatchFold(local.title).empty() || AlbumMatchFold(local.albumArtist).empty()) return result;
  if(releases.size()>100) { result.status=AlbumMatchStatus::Ambiguous; return result; }
  AlbumTrackMap localPositions;
  const bool localComplete=AlbumMatchLayout(local,localPositions);
  std::set<std::string> seen;
  bool uncertain=false;
  for(const auto &release:releases) {
    if(!AlbumMatchEqual(local.title,release.title)) continue;
    if(!AlbumMatchEqual(local.albumArtist,release.albumArtist)) {
      if(AlbumMatchFold(release.albumArtist).empty()) uncertain=true;
      continue;
    }
    const auto id=NormalizeReleaseMbid(release.releaseMbid);
    if(id.empty() || !seen.insert(id).second) { uncertain=true; continue; }
    if(local.trackCount>0 && release.trackCount>0 && local.trackCount!=release.trackCount) continue;
    if(local.discCount>0 && release.discCount>0 && local.discCount!=release.discCount) continue;
    AlbumMatchCandidate c;
    c.releaseMbid=id; c.score=40;
    if(local.trackCount>0 && local.trackCount==release.trackCount) c.score+=10;
    if(local.discCount>0 && local.discCount==release.discCount) c.score+=5;
    if(local.year>0 && local.year==release.year) c.score+=5;
    AlbumTrackMap remotePositions;
    if(localComplete && AlbumMatchLayout(release,remotePositions)) {
      bool same=true, durationConflict=false, artistUnknown=false;
      unsigned durationMatches=0;
      for(const auto &p:localPositions) {
        auto q=remotePositions.find(p.first);
        if(q==remotePositions.end() || !AlbumMatchEqual(p.second->title,q->second->title)) { same=false; break; }
        const auto &a=*p.second; const auto &b=*q->second;
        if(!a.artist.empty() && !b.artist.empty() && !AlbumMatchEqual(a.artist,b.artist)) { same=false; break; }
        if(a.artist.empty() || b.artist.empty()) artistUnknown=true;
        if(a.durationMs>0 && b.durationMs>0) {
          const auto delta=a.durationMs>b.durationMs?a.durationMs-b.durationMs:b.durationMs-a.durationMs;
          if(delta>5000) durationConflict=true; else ++durationMatches;
        }
      }
      if(!same || durationConflict) continue;
      c.score+=30;
      if(durationMatches==localPositions.size()) c.score+=5;
      // Compilations require per-track artist evidence, not just a shared title.
      const bool compilation=AlbumMatchEqual(local.albumArtist,"Various Artists");
      c.verified=(!compilation || !artistUnknown) &&
        !(local.year>0 && release.year>0 && local.year!=release.year);
    }
    result.candidates.push_back(c);
  }
  std::sort(result.candidates.begin(),result.candidates.end(),[](const AlbumMatchCandidate &a,const AlbumMatchCandidate &b){
    return a.score!=b.score?a.score>b.score:a.releaseMbid<b.releaseMbid;
  });
  if(result.candidates.empty()) {
    if(uncertain || !completeResultSet) result.status=AlbumMatchStatus::Ambiguous;
  } else if(result.candidates.size()>1 || uncertain || !completeResultSet) {
    result.status=AlbumMatchStatus::Ambiguous;
  } else if(result.candidates.front().verified) {
    result.status=AlbumMatchStatus::Exact;
    result.releaseMbid=result.candidates.front().releaseMbid;
  } else result.status=AlbumMatchStatus::Probable;
  return result;
}
}
#endif
