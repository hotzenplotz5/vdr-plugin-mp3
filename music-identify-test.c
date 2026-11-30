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
  // Explicit review never overwrites an existing assignment, even when
  // only one exact candidate remains. Manual confirmation is evidence-bound.
  local.tracks[0].title="Track";
  page.complete=true;page.releases={one,two};
  page.releases[0].album.tracks.clear();page.releases[1].album.tracks.clear();
  auto review=IdentifyAlbum(true,store,key,local,200,search,lookup,pace,OnlineCancel(),true);
  assert(review.status==IdentificationStatus::Ambiguous&&review.match.candidates.size()==2);
  assert(store.Get(key,AlbumEvidenceSignature(local),out)==AssignmentStatus::Found&&out.releaseMbid==a);
  assert(ConfirmAlbumCandidate(store,other,local,review,b,201).status==IdentificationStatus::Error);
  assert(ConfirmAlbumCandidate(store,key,local,review,"76df3287-6cda-33eb-8e9a-044b5e15ffdf",201).status==IdentificationStatus::Error);
  auto changed=local;changed.tracks[0].title="Changed";
  assert(ConfirmAlbumCandidate(store,key,changed,review,b,201).status==IdentificationStatus::Error);
  assert(ConfirmAlbumCandidate(store,key,local,review,b,201,[]{return true;}).status==IdentificationStatus::Cancelled);
  const auto manual=ConfirmAlbumCandidate(store,key,local,review,b,201);
  assert(manual.status==IdentificationStatus::Manual&&manual.assignment.kind==AssignmentKind::Manual&&manual.assignment.releaseMbid==b);
  assert(store.Get(key,AlbumEvidenceSignature(local),out)==AssignmentStatus::Found&&out.releaseMbid==b&&out.kind==AssignmentKind::Manual);
  page.releases.resize(1);
  auto exactReview=IdentifyAlbum(true,store,key,local,202,search,lookup,pace,OnlineCancel(),true);
  assert(exactReview.status==IdentificationStatus::Probable&&exactReview.match.status==AlbumMatchStatus::Exact);
  assert(store.Get(key,AlbumEvidenceSignature(local),out)==AssignmentStatus::Found&&out.releaseMbid==b);
  local.releaseMbid=a;
  assert(ConfirmAlbumCandidate(store,key,local,review,b,203).status==IdentificationStatus::Error);
  assert(IdentifyAlbum(true,store,key,local,203,search,lookup,pace,OnlineCancel(),true).status==IdentificationStatus::Tagged);
  // Refresh tagged and confirmed releases without searching or reassigning.
  one.metadata.title="Refreshed";
  const int beforeSearch=searches,beforeLookup=lookups;
  auto refreshed=RefreshAlbumMetadata(true,store,key,local,300,lookup);
  assert(refreshed.status==IdentificationStatus::Tagged&&refreshed.metadata.title=="Refreshed");
  assert(searches==beforeSearch&&lookups==beforeLookup+1);
  local.releaseMbid.clear();
  two.metadata.releaseMbid=b;two.metadata.title="Manual refresh";two.metadata.artist="Artist";
  two.metadata.discCount=1;two.metadata.trackCount=1;
  refreshed=RefreshAlbumMetadata(true,store,key,local,301,lookup);
  assert(refreshed.status==IdentificationStatus::Cached&&refreshed.metadata.title=="Manual refresh");
  assert(refreshed.assignment.kind==AssignmentKind::Manual&&refreshed.assignment.releaseMbid==b);
  assert(store.Get(key,AlbumEvidenceSignature(local),out)==AssignmentStatus::Found&&out.releaseMbid==b&&out.updated==201);
  lookupStatus=BrainzStatus::Retry;
  assert(RefreshAlbumMetadata(true,store,key,local,302,lookup).status==IdentificationStatus::Retry);
  ReleaseMetadata previous;
  assert(store.GetReleaseMetadata(b,previous)&&previous.title=="Manual refresh"&&previous.fetched==301);
  assert(RefreshAlbumMetadata(false,store,key,local,303,lookup).status==IdentificationStatus::Disabled);
  assert(RefreshAlbumMetadata(true,store,key,local,303,lookup,[]{return true;}).status==IdentificationStatus::Cancelled);
  const EnrichmentKey missing{"missing","Artist","Album"};
  assert(RefreshAlbumMetadata(true,store,missing,local,303,lookup).status==IdentificationStatus::NoMatch);
  assert(searches==beforeSearch&&lookups==beforeLookup+3);
  // Evidence changes while the provider is answering: neither an exact
  // automatic match nor a refresh may persist the obsolete response.
  lookupStatus=BrainzStatus::Found;
  page.releases={one};page.releases[0].album.tracks.clear();page.complete=true;
  int validations=0;
  const auto invalidated=[&]{++validations;return false;};
  assert(IdentifyAlbum(true,store,missing,local,400,search,lookup,pace,OnlineCancel(),false,invalidated).status==IdentificationStatus::Error);
  assert(validations==1&&store.Get(missing,AlbumEvidenceSignature(local),out)==AssignmentStatus::Missing);
  assert(RefreshAlbumMetadata(true,store,key,local,401,lookup,OnlineCancel(),invalidated).status==IdentificationStatus::Error);
  assert(validations==2&&store.GetReleaseMetadata(b,previous)&&previous.fetched==301);
  bool cancelledDuringLookup=false;
  const BrainzLookupFn delayed=[&](const std::string &id,BrainzRelease &value,const OnlineCancel &stop){
    auto status=lookup(id,value,stop);cancelledDuringLookup=true;return status;
  };
  assert(IdentifyAlbum(true,store,missing,local,402,search,delayed,pace,[&]{return cancelledDuringLookup;}).status==IdentificationStatus::Cancelled);
  assert(store.Get(missing,AlbumEvidenceSignature(local),out)==AssignmentStatus::Missing);
  std::puts("MUSIC_IDENTIFY_STALE_PROVIDER=PASS");
  std::puts("MUSIC_IDENTIFY_REFRESH=PASS");
  std::puts("MUSIC_IDENTIFY_MANUAL=PASS");
  std::puts("MUSIC_IDENTIFY=PASS");
}
