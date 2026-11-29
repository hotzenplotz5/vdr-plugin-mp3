// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-identify.h"
#include <cassert>
#include <cstdio>
using namespace mp3library;
int main(){
  const std::string a="76df3287-6cda-33eb-8e9a-044b5e15ffdd",b="99b09d02-9cc9-3fed-8431-f162165a9371";
  EnrichmentStore store;assert(store.Open(":memory:"));
  AlbumMatchData local;
  local.title="Album";local.albumArtist="Artist";local.year=2000;local.discCount=1;local.trackCount=1;
  AlbumMatchTrack t;
  t.disc=1;t.number=1;t.title="Track";t.artist="Artist";t.durationMs=123000;local.tracks.push_back(t);
  BrainzRelease one,two;
  one.album=local;one.album.releaseMbid=a;
  two.album=local;two.album.releaseMbid=b;
  one.metadata.releaseMbid=a;one.metadata.title="Online Album";one.metadata.artist="Online Artist";
  one.metadata.firstReleaseDate="1999";one.metadata.releaseDate="2000";one.metadata.discCount=1;one.metadata.trackCount=1;
  BrainzSearchResult page;
  page.complete=true;page.releases={one};
  page.releases[0].album.tracks.clear();
  int searches=0,lookups=0,pauses=0;
  BrainzStatus lookupStatus=BrainzStatus::Found;
  const BrainzSearchFn search=[&](const AlbumMatchData&,BrainzSearchResult &out,const OnlineCancel&){
    ++searches;out=page;return BrainzStatus::Found;
  };
  const BrainzLookupFn lookup=[&](const std::string &id,BrainzRelease &out,const OnlineCancel&){
    ++lookups;out=id==a?one:two;return lookupStatus;
  };
  const BrainzPaceFn pace=[&](const OnlineCancel&){++pauses;return true;};
  const EnrichmentKey key{"source","Artist","Album"},other{"other","Artist","Album"};
  auto run=[&](bool enabled,const EnrichmentKey &k,const OnlineCancel &cancel){
    return IdentifyAlbum(enabled,store,k,local,100,search,lookup,pace,cancel);
  };
  assert(run(false,key,OnlineCancel()).status==IdentificationStatus::Disabled&&searches==0&&lookups==0);
  local.releaseMbid=b;
  assert(run(true,key,OnlineCancel()).status==IdentificationStatus::Tagged&&searches==0&&lookups==0);
  local.releaseMbid.clear();
  assert(run(true,key,[]{return true;}).status==IdentificationStatus::Cancelled&&searches==0);
  auto result=run(true,key,OnlineCancel());
  assert(result.status==IdentificationStatus::Matched&&result.assignment.releaseMbid==a&&searches==1&&lookups==1&&pauses==1);
  assert(result.metadata.title=="Online Album"&&result.metadata.firstReleaseDate=="1999"&&result.metadata.fetched==100);
  auto cached=run(true,key,OnlineCancel());
  assert(cached.status==IdentificationStatus::Cached&&searches==1&&lookups==1);
  assert(cached.metadata.title=="Online Album"&&local.title=="Album"&&local.albumArtist=="Artist");
  page.complete=false;
  assert(run(true,other,OnlineCancel()).status==IdentificationStatus::Ambiguous&&lookups==1);
  page.complete=true;
  page.releases.push_back(two);page.releases[1].album.tracks.clear();
  assert(run(true,other,OnlineCancel()).status==IdentificationStatus::Ambiguous&&lookups==3);
  AlbumAssignment out;
  assert(store.Get(other,AlbumEvidenceSignature(local),out)==AssignmentStatus::Missing);
  page.releases.resize(1);lookupStatus=BrainzStatus::Retry;
  assert(run(true,other,OnlineCancel()).status==IdentificationStatus::Retry);
  assert(store.Get(other,AlbumEvidenceSignature(local),out)==AssignmentStatus::Missing);
  lookupStatus=BrainzStatus::Found;
  assert(store.PutManual(other,AlbumEvidenceSignature(local),b,101));
  local.tracks[0].title="Edited";
  assert(run(true,other,OnlineCancel()).status==IdentificationStatus::StaleManual);
  assert(run(false,other,OnlineCancel()).status==IdentificationStatus::Disabled);
  std::puts("MUSIC_IDENTIFY=PASS");
}
