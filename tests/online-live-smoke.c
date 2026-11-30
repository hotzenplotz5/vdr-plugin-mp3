// SPDX-License-Identifier: GPL-2.0-or-later
// Explicit opt-in smoke. No local library, credentials, cache, retry or file
// writes. Only fixed public metadata; not a required CI/provider dependency.
#include "../music-brainz.h"
#include <cstdio>
#include <thread>
using namespace mp3library;

int main(){
  // Public European CD edition, not a release-group ID.
  // https://musicbrainz.org/release/52709206-8816-3c12-9ff6-f957f2f1eecf
  const std::string id="52709206-8816-3c12-9ff6-f957f2f1eecf";
  AlbumMatchData query;query.title="OK Computer";query.albumArtist="Radiohead";
  BrainzSearchResult results;
  const auto searched=BrainzHttps::Search(true,query,results);
  bool searchOk=searched==BrainzStatus::Found&&!results.releases.empty();
  if(searchOk){
    searchOk=false;
    for(const auto &r:results.releases)
      if(AlbumMatchEqual(r.album.title,query.title)&&AlbumMatchEqual(r.album.albumArtist,query.albumArtist))
        searchOk=true;
  }
  std::printf("MUSIC_LIVE_SEARCH=%s status=%d candidates=%zu\n",searchOk?"PASS":"FAIL",
              static_cast<int>(searched),results.releases.size());
  if(!searchOk)return 1;
  std::this_thread::sleep_for(std::chrono::milliseconds(1100));
  BrainzRelease release;
  const auto looked=BrainzHttps::Lookup(true,id,release);
  AlbumTrackMap layout;
  const bool lookupOk=looked==BrainzStatus::Found&&release.album.releaseMbid==id&&
    AlbumMatchEqual(release.album.title,query.title)&&AlbumMatchEqual(release.album.albumArtist,query.albumArtist)&&
    release.album.trackCount==12&&AlbumMatchLayout(release.album,layout)&&release.metadata.releaseMbid==id;
  std::printf("MUSIC_LIVE_LOOKUP=%s status=%d tracks=%d\n",lookupOk?"PASS":"FAIL",static_cast<int>(looked),release.album.trackCount);
  if(!lookupOk)return 2;
  std::this_thread::sleep_for(std::chrono::milliseconds(1100));
  Artwork cover;
  const auto fetched=CoverHttps::Fetch(id,cover);
  const bool coverOk=fetched==OnlineCoverStatus::Found&&!cover.bytes.empty();
  std::printf("MUSIC_LIVE_COVER=%s status=%d bytes=%zu\n",coverOk?"PASS":"FAIL",static_cast<int>(fetched),cover.bytes.size());
  if(!coverOk)return 3;
  std::puts("MUSIC_LIVE_PROVIDER_SMOKE=PASS");
  return 0;
}
