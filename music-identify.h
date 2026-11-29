// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_IDENTIFY_H
#define VDR_MP3_MUSIC_IDENTIFY_H
#include "music-brainz.h"
#include "music-enrichment.h"
#include <thread>

namespace mp3library {
enum class IdentificationStatus {
  Disabled, Cancelled, Tagged, Cached, Matched, Probable, Ambiguous,
  NoMatch, StaleManual, Retry, Error
};
struct IdentificationResult {
  IdentificationStatus status=IdentificationStatus::Error;
  AlbumMatchResult match;
  AlbumAssignment assignment;
  ReleaseMetadata metadata; // optional, separate from local catalog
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
  const OnlineCancel &cancel={}) {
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
  const auto saved=store.Get(key,evidence,out.assignment);
  if(OnlineCancelled(cancel)){out=IdentificationResult();out.status=IdentificationStatus::Cancelled;return out;}
  if(saved==AssignmentStatus::Error)return out;
  if(saved==AssignmentStatus::Found){
    store.GetReleaseMetadata(out.assignment.releaseMbid,out.metadata);
    out.status=IdentificationStatus::Cached;return out;
  }
  if(saved==AssignmentStatus::Stale&&out.assignment.kind==AssignmentKind::Manual){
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
  for(const auto &r:page.releases)summaries.push_back(r.album);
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
  std::map<std::string,ReleaseMetadata> metadata;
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
    if(release.metadata.releaseMbid==candidate.releaseMbid)
      metadata.emplace(candidate.releaseMbid,std::move(release.metadata));
    *item=std::move(release.album);
  }
  if(OnlineCancelled(cancel)){out.status=IdentificationStatus::Cancelled;return out;}
  out.match=MatchAlbum(local,details,true);
  switch(out.match.status){
    case AlbumMatchStatus::Exact:
      if(!store.PutAutomatic(key,evidence,out.match,now)){out.status=IdentificationStatus::Error;break;}
      out.assignment.releaseMbid=out.match.releaseMbid;
      out.assignment.kind=AssignmentKind::Automatic;
      out.assignment.score=out.match.candidates.front().score;
      out.assignment.updated=now;
      // Supplementary metadata is optional: a storage failure must not
      // roll back a confirmed identity or overwrite local metadata.
      {
        auto m=metadata.find(out.match.releaseMbid);
        if(m!=metadata.end()){
          m->second.fetched=now;
          if(store.PutReleaseMetadata(m->second))out.metadata=std::move(m->second);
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
// Live adapter, called only after explicit online opt-in from a worker.
inline IdentificationResult IdentifyAlbumOnline(bool enabled,EnrichmentStore &store,
  const EnrichmentKey &key,const AlbumMatchData &local,std::int64_t now,const OnlineCancel &cancel={}) {
  return IdentifyAlbum(enabled,store,key,local,now,
    [](const AlbumMatchData &a,BrainzSearchResult &r,const OnlineCancel &c){return BrainzHttps::Search(true,a,r,c);},
    [](const std::string &id,BrainzRelease &r,const OnlineCancel &c){return BrainzHttps::Lookup(true,id,r,c);},
    BrainzPace,cancel);
}
}
#endif
