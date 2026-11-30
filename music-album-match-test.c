// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-album-match.h"
#include <cassert>
#include <cstdio>
using namespace mp3library;
static const std::string a="76df3287-6cda-33eb-8e9a-044b5e15ffdd";
static const std::string b="99b09d02-9cc9-3fed-8431-f162165a9371";
static AlbumMatchData Album(const std::string &id) {
  AlbumMatchData d;
  d.title="Grüße & Musik"; d.albumArtist="Various Artists"; d.releaseMbid=id;
  d.year=2001; d.discCount=2; d.trackCount=2;
  AlbumMatchTrack t;
  t.disc=1; t.number=1; t.title="First"; t.artist="One"; t.durationMs=120000; d.tracks.push_back(t);
  t.disc=2; t.title="Second"; t.artist="Two"; t.durationMs=180000; d.tracks.push_back(t);
  return d;
}
int main() {
  auto local=Album(""), first=Album(a), second=Album(b);
  auto r=MatchAlbum(local,{first},true);
  assert(r.status==AlbumMatchStatus::Exact && r.releaseMbid==a);
  assert(MatchAlbum(local,{first},false).status==AlbumMatchStatus::Ambiguous);
  assert(MatchAlbum(local,{first,second},true).status==AlbumMatchStatus::Ambiguous);
  auto reversed=MatchAlbum(local,{second,first},true);
  assert(reversed.candidates.size()==2 && reversed.candidates.front().releaseMbid==a);
  second.year=2020;
  assert(MatchAlbum(local,{first,second},true).status==AlbumMatchStatus::Ambiguous);
  assert(MatchAlbum(local,{second},true).status==AlbumMatchStatus::Probable);
  second=Album(b); second.albumArtist="Wrong artist";
  assert(MatchAlbum(local,{second},true).status==AlbumMatchStatus::NoMatch);
  second=Album(b); second.tracks[1].artist="Wrong artist";
  assert(MatchAlbum(local,{second},true).status==AlbumMatchStatus::NoMatch);
  second=Album(b); second.tracks[1].disc=1;
  assert(MatchAlbum(local,{second},true).status==AlbumMatchStatus::Probable);
  second=Album(b); second.tracks.pop_back();
  assert(MatchAlbum(local,{second},true).status==AlbumMatchStatus::Probable);
  assert(MatchAlbum(local,{first,second},true).status==AlbumMatchStatus::Ambiguous);
  second=Album(b); second.trackCount=3;
  assert(MatchAlbum(local,{second},true).status==AlbumMatchStatus::NoMatch);
  second=Album(b); second.tracks[0].artist="";
  assert(MatchAlbum(local,{second},true).status==AlbumMatchStatus::Probable);
  second=Album(b); second.tracks[0].durationMs+=6000;
  assert(MatchAlbum(local,{second},true).status==AlbumMatchStatus::NoMatch);
  second=Album(b); second.tracks[0].title="  FIRST  ";
  assert(MatchAlbum(local,{second},true).status==AlbumMatchStatus::Exact);
#ifdef HAVE_MUSIC_UTF8PROC
  second.title="GRÜSSE & MUSIK";
  assert(MatchAlbum(local,{second},true).status==AlbumMatchStatus::Exact);
#endif
  // Missing disc numbers or differently spelled album artists must not
  // silently produce exact matches. Keep a possible edition manual-only.
  auto unnumbered=local;unnumbered.discCount=0;unnumbered.tracks[0].disc=0;
  assert(MatchAlbum(unnumbered,{first},true).status==AlbumMatchStatus::Probable);
  auto spelling=first;spelling.albumArtist="Various-Artists";
  assert(MatchAlbum(local,{spelling},true).status==AlbumMatchStatus::NoMatch);
  auto triple=local;triple.discCount=3;triple.trackCount=3;
  auto extra=triple.tracks.back();extra.disc=3;extra.title="Third";triple.tracks.push_back(extra);
  auto tripleRelease=triple;tripleRelease.releaseMbid=a;
  assert(MatchAlbum(triple,{tripleRelease},true).status==AlbumMatchStatus::Exact);
  auto deluxe=tripleRelease;deluxe.releaseMbid=b;deluxe.trackCount=4;
  extra.number=2;extra.title="Bonus";deluxe.tracks.push_back(extra);
  assert(MatchAlbum(triple,{deluxe},true).status==AlbumMatchStatus::NoMatch);
  assert(MatchAlbum(triple,{tripleRelease,deluxe},true).releaseMbid==a);
  std::puts("MUSIC_ALBUM_MATCH_EDGE_CASES=PASS");
  local.releaseMbid=b;
  r=MatchAlbum(local,{first},true);
  assert(r.status==AlbumMatchStatus::Tagged && r.releaseMbid==b);
  std::puts("MUSIC_ALBUM_MATCH=PASS");
}
