// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_IDENTIFY_H
#define VDR_MP3_MUSIC_IDENTIFY_H
#include "music-brainz.h"
#include "music-enrichment.h"
#include <thread>

namespace mp3library {
enum class IdentificationStatus {
  Disabled, Cancelled, Tagged, Cached, Matched, Manual, Probable, Ambiguous,
  NoMatch, StaleManual, Retry, Error
};
struct IdentificationCandidateInfo {
  ReleaseMetadata metadata;
  bool detailed=false;
};
struct IdentificationResult {
  IdentificationStatus status=IdentificationStatus::Error;
  AlbumMatchResult match;
  AlbumAssignment assignment;
  ReleaseMetadata metadata; // optional, separate from local catalog
  EnrichmentKey key;
  std::string evidence; // local-only, required to reject obsolete manual selection
  std::map<std::string,IdentificationCandidateInfo> candidateInfo;
};
using BrainzSearchFn=std::function<BrainzStatus(const AlbumMatchData&,BrainzSearchResult&,const OnlineCancel&)>;
using BrainzLookupFn=std::function<BrainzStatus(const std::string&,BrainzRelease&,const OnlineCancel&)>;
using BrainzPaceFn=std::function<bool(const OnlineCancel&)>;
constexpr std::size_t MaxIdentificationLookups=5;

// Explicit worker job only. There is no timer, automatic rescan, retry loop,
// or background thread here. Pace between distinct calls, not on cache hits.
// If another worker occupies the shared provider slot, return Retry rather
// than waiting indefinitely or starting a new request.
inline bool BrainzPace(const OnlineCancel &cancel) {
  if(OnlineCancelled(cancel)) return false;
  // A single bounded sleep in the owning worker. No OSD/audio thread access.
  std::this_thread::sleep_for(std::chrono::milliseconds(1050));
  return !OnlineCancelled(cancel);
}
inline IdentificationStatus IdentificationTransportFailure(BrainzStatus status) {
  if(status==BrainzStatus::Cancelled) return IdentificationStatus::Cancelled;
  if(status==BrainzStatus::Disabled) return IdentificationStatus::Disabled;
  return IdentificationStatus::Retry;
}
inline IdentificationResult IdentifyAlbum(bool enabled,EnrichmentStore &store,
  const EnrichmentKey &key,const AlbumMatchData &local,std::int64_t now,
  const BrainzSearchFn &search,const BrainzLookupFn &lookup,const BrainzPaceFn &pace,
  const OnlineCancel &cancel={},bool review=false,const std::function<bool()> &validate={}) {
  IdentificationResult out;
  if(!enabled){out.status=IdentificationStatus::Disabled;return out;}
  if(OnlineCancelled(cancel)){out.status=IdentificationStatus::Cancelled;return out;}
  const auto tagged=MatchAlbum(local,{},false);
  if(tagged.status==AlbumMatchStatus::Tagged){
    out.status=IdentificationStatus::Tagged;out.match=tagged;
    out.assignment.releaseMbid=tagged.releaseMbid;return out;
  }
  const auto evidence=AlbumEvidenceSignature(local);
  if(evidence.empty()||now<0)return out;
  out.key=key;out.evidence=evidence;
  const auto saved=store.Get(key,evidence,out.assignment);
  if(OnlineCancelled(cancel)){out=IdentificationResult();out.status=IdentificationStatus::Cancelled;return out;}
  if(saved==AssignmentStatus::Error)return out;
  if(!review&&saved==AssignmentStatus::Found){
    store.GetReleaseMetadata(out.assignment.releaseMbid,out.metadata);
    out.status=IdentificationStatus::Cached;return out;
  }
  if(!review&&saved==AssignmentStatus::Stale&&out.assignment.kind==AssignmentKind::Manual){
    out.status=IdentificationStatus::StaleManual;return out;
  }
  out.assignment=AlbumAssignment();
  if(BrainzSearchUrl(local).empty()){out.status=IdentificationStatus::NoMatch;return out;}
  if(!search||!lookup||!pace)return out;
  BrainzSearchResult page;
  const auto searchStatus=search(local,page,cancel);
  if(OnlineCancelled(cancel)){out.status=IdentificationStatus::Cancelled;return out;}
  if(searchStatus!=BrainzStatus::Found){out.status=IdentificationTransportFailure(searchStatus);return out;}
  if(page.releases.size()>BrainzSearchLimit){out.status=IdentificationStatus::Retry;return out;}
  std::vector<AlbumMatchData> summaries;
  for(const auto &r:page.releases){
    summaries.push_back(r.album);
    IdentificationCandidateInfo info;
    info.metadata=r.metadata;
    // Injected providers may omit supplemental metadata.
    if(info.metadata.releaseMbid!=r.album.releaseMbid){
      info.metadata=ReleaseMetadata();
      info.metadata.releaseMbid=r.album.releaseMbid;
      info.metadata.title=r.album.title;info.metadata.artist=r.album.albumArtist;
      info.metadata.releaseDate=r.date;info.metadata.country=r.country;
    }
    out.candidateInfo.emplace(r.album.releaseMbid,std::move(info));
  }
  out.match=MatchAlbum(local,summaries,page.complete);
  // Do not inspect an unbounded number of editions or treat a truncated
  // search page as exhaustive. Return candidates for later manual selection.
  if(!page.complete||out.match.candidates.size()>MaxIdentificationLookups){
    out.status=IdentificationStatus::Ambiguous;return out;
  }
  if(out.match.candidates.empty()){
    out.status=out.match.status==AlbumMatchStatus::Ambiguous?IdentificationStatus::Ambiguous:IdentificationStatus::NoMatch;
    return out;
  }
  std::vector<AlbumMatchData> details;
  // Retain all search candidates as evidence, including rejected summaries.
  // Replace only the candidates selected for detailed lookup.
  details=summaries;
  for(const auto &candidate:out.match.candidates){
    if(OnlineCancelled(cancel)||!pace(cancel)){out.status=IdentificationStatus::Cancelled;return out;}
    BrainzRelease release;
    const auto status=lookup(candidate.releaseMbid,release,cancel);
    if(OnlineCancelled(cancel)){out.status=IdentificationStatus::Cancelled;return out;}
    if(status!=BrainzStatus::Found){out.status=IdentificationTransportFailure(status);return out;}
    if(NormalizeReleaseMbid(release.album.releaseMbid)!=candidate.releaseMbid){
      out.status=IdentificationStatus::Retry;return out;
    }
    AlbumTrackMap positions;
    if(!AlbumMatchLayout(release.album,positions)){out.status=IdentificationStatus::Retry;return out;}
    auto item=std::find_if(details.begin(),details.end(),[&](const AlbumMatchData &d){
      return NormalizeReleaseMbid(d.releaseMbid)==candidate.releaseMbid;
    });
    if(item==details.end()){out.status=IdentificationStatus::Retry;return out;}
    if(release.metadata.releaseMbid==candidate.releaseMbid){
      auto &info=out.candidateInfo[candidate.releaseMbid];
      info.metadata=std::move(release.metadata);info.detailed=true;
    }
    *item=std::move(release.album);
  }
  if(OnlineCancelled(cancel)){out.status=IdentificationStatus::Cancelled;return out;}
  out.match=MatchAlbum(local,details,true);
  switch(out.match.status){
    case AlbumMatchStatus::Exact:
      if(review){out.status=IdentificationStatus::Probable;break;}
      // Source evidence may change during a slow provider request. Recheck
      // immediately before any automatic persistence, not just before search.
      if(validate&&!validate()){out.status=OnlineCancelled(cancel)?IdentificationStatus::Cancelled:IdentificationStatus::Error;break;}
      if(OnlineCancelled(cancel)){out.status=IdentificationStatus::Cancelled;break;}
      if(!store.PutAutomatic(key,evidence,out.match,now)){out.status=IdentificationStatus::Error;break;}
      out.assignment.releaseMbid=out.match.releaseMbid;
      out.assignment.kind=AssignmentKind::Automatic;
      out.assignment.score=out.match.candidates.front().score;
      out.assignment.updated=now;
      // Supplementary metadata is optional: a storage failure must not
      // roll back a confirmed identity or overwrite local metadata.
      {
        auto m=out.candidateInfo.find(out.match.releaseMbid);
        if(m!=out.candidateInfo.end()&&m->second.detailed){
          m->second.metadata.fetched=now;
          if(store.PutReleaseMetadata(m->second.metadata))out.metadata=m->second.metadata;
        }
      }
      out.status=IdentificationStatus::Matched;break;
    case AlbumMatchStatus::Probable:out.status=IdentificationStatus::Probable;break;
    case AlbumMatchStatus::Ambiguous:out.status=IdentificationStatus::Ambiguous;break;
    case AlbumMatchStatus::NoMatch:out.status=IdentificationStatus::NoMatch;break;
    case AlbumMatchStatus::Tagged:out.status=IdentificationStatus::Tagged;break;
  }
  return out;
}
// Manual confirmation is allowed only for a previously offered candidate,
// the exact same local album evidence, and no authoritative embedded ID.
// It performs no provider request and never overwrites source tags.
inline IdentificationResult ConfirmAlbumCandidate(EnrichmentStore &store,
    const EnrichmentKey &key,const AlbumMatchData &local,const IdentificationResult &previous,
    const std::string &release,std::int64_t now,const OnlineCancel &cancel={}){
  IdentificationResult out;
  if(OnlineCancelled(cancel)){out.status=IdentificationStatus::Cancelled;return out;}
  const auto id=NormalizeReleaseMbid(release),evidence=AlbumEvidenceSignature(local);
  if(id.empty()||evidence.empty()||!local.releaseMbid.empty()||
     evidence!=previous.evidence||key.source!=previous.key.source||
     key.artist!=previous.key.artist||key.album!=previous.key.album||
     (previous.status!=IdentificationStatus::Probable&&previous.status!=IdentificationStatus::Ambiguous&&
      previous.status!=IdentificationStatus::Matched))return out;
  if(std::none_of(previous.match.candidates.begin(),previous.match.candidates.end(),
      [&](const AlbumMatchCandidate &candidate){return candidate.releaseMbid==id;}))return out;
  if(!store.PutManual(key,evidence,id,now))return out;
  out.status=IdentificationStatus::Manual;
  out.key=key;out.evidence=evidence;
  out.assignment.releaseMbid=id;out.assignment.kind=AssignmentKind::Manual;out.assignment.updated=now;
  const auto m=previous.candidateInfo.find(id);
  if(m!=previous.candidateInfo.end()&&m->second.detailed){
    auto metadata=m->second.metadata;metadata.fetched=now;
    if(store.PutReleaseMetadata(metadata))out.metadata=std::move(metadata);
  }
  if(out.metadata.releaseMbid.empty())store.GetReleaseMetadata(id,out.metadata);
  return out;
}
// Explicit refresh of a known release only. No search, reassignment or tag
// rewrite; failed refreshes leave previously stored metadata untouched.
inline IdentificationResult RefreshAlbumMetadata(bool enabled,EnrichmentStore &store,
    const EnrichmentKey &key,const AlbumMatchData &local,std::int64_t now,
    const BrainzLookupFn &lookup,const OnlineCancel &cancel={},const std::function<bool()> &validate={}){
  IdentificationResult out;
  if(!enabled){out.status=IdentificationStatus::Disabled;return out;}
  if(OnlineCancelled(cancel)){out.status=IdentificationStatus::Cancelled;return out;}
  if(now<0||!lookup)return out;
  const auto tag=NormalizeReleaseMbid(local.releaseMbid);
  if(!local.releaseMbid.empty()&&tag.empty())return out;
  if(!tag.empty()){
    out.assignment.releaseMbid=tag;
  }else{
    const auto evidence=AlbumEvidenceSignature(local);
    if(evidence.empty())return out;
    const auto status=store.Get(key,evidence,out.assignment);
    if(status==AssignmentStatus::Missing){out.status=IdentificationStatus::NoMatch;return out;}
    if(status==AssignmentStatus::Stale){
      out.status=out.assignment.kind==AssignmentKind::Manual?IdentificationStatus::StaleManual:IdentificationStatus::NoMatch;
      return out;
    }
    if(status!=AssignmentStatus::Found)return out;
  }
  if(OnlineCancelled(cancel)){out.status=IdentificationStatus::Cancelled;return out;}
  BrainzRelease release;
  const auto status=lookup(out.assignment.releaseMbid,release,cancel);
  if(OnlineCancelled(cancel)){out.status=IdentificationStatus::Cancelled;return out;}
  if(status!=BrainzStatus::Found){out.status=IdentificationTransportFailure(status);return out;}
  if(release.album.releaseMbid!=out.assignment.releaseMbid||
     release.metadata.releaseMbid!=out.assignment.releaseMbid)return out;
  if(validate&&!validate()){out.status=OnlineCancelled(cancel)?IdentificationStatus::Cancelled:IdentificationStatus::Error;return out;}
  if(OnlineCancelled(cancel)){out.status=IdentificationStatus::Cancelled;return out;}
  release.metadata.fetched=now;
  if(!store.PutReleaseMetadata(release.metadata))return out;
  if(!store.GetReleaseMetadata(out.assignment.releaseMbid,out.metadata))return out;
  out.status=tag.empty()?IdentificationStatus::Cached:IdentificationStatus::Tagged;
  return out;
}
// Live adapter, called only after explicit online opt-in from a worker.
inline IdentificationResult IdentifyAlbumOnline(bool enabled,EnrichmentStore &store,
  const EnrichmentKey &key,const AlbumMatchData &local,std::int64_t now,const OnlineCancel &cancel={},bool review=false,const std::function<bool()> &validate={}) {
  return IdentifyAlbum(enabled,store,key,local,now,
    [](const AlbumMatchData &a,BrainzSearchResult &r,const OnlineCancel &c){return BrainzHttps::Search(true,a,r,c);},
    [](const std::string &id,BrainzRelease &r,const OnlineCancel &c){return BrainzHttps::Lookup(true,id,r,c);},
    BrainzPace,cancel,review,validate);
}
}
#endif
