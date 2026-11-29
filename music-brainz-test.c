// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-brainz.h"
#include <cassert>
#include <cstdio>
using namespace mp3library;
int main() {
  const std::string id="76df3287-6cda-33eb-8e9a-044b5e15ffdd";
  const std::string group="99b09d02-9cc9-3fed-8431-f162165a9371";
  AlbumMatchData local;
  local.title="A & B"; local.albumArtist="One";
  assert(BrainzSearchUrl(local)=="https://musicbrainz.org/ws/2/release/?fmt=json&limit=20&query=release%3A%22A%20%26%20B%22%20AND%20artist%3A%22One%22");
  local.title="x\" OR *";
  assert(BrainzSearchUrl(local).find("%5C%22")!=std::string::npos);
  local.title="\n";
  assert(BrainzSearchUrl(local).empty());
  assert(BrainzLookupUrl("https://evil.example").empty());
  assert(BrainzLookupUrl(id).find("/release/"+id+"?")!=std::string::npos);
  const std::string fields="\"id\":\""+id+"\",\"title\":\"A & B\",\"artist-credit\":[{\"name\":\"One\",\"joinphrase\":\"\",\"artist\":{\"id\":\"76df3287-6cda-33eb-8e9a-044b5e15ffde\"}}],\"date\":\"2001-05\",\"release-group\":{\"id\":\""+group+"\",\"first-release-date\":\"1999\",\"primary-type\":\"Album\"},\"country\":\"DE\",\"label-info\":[{\"label\":{\"name\":\"Fixture Label\"}}]";
  BrainzSearchResult search;
  assert(BrainzParseSearch("{\"count\":1,\"offset\":0,\"releases\":[{"+fields+",\"track-count\":2}]}",search));
  assert(search.complete && search.releases.size()==1 && search.releases[0].album.trackCount==2);
  assert(search.releases[0].releaseGroupMbid==group);
  assert(BrainzParseSearch("{\"count\":2,\"offset\":0,\"releases\":[{"+fields+"}]}",search) && !search.complete);
  assert(BrainzParseSearch("{\"count\":0,\"offset\":0,\"releases\":[]}",search) && search.complete);
  assert(!BrainzParseSearch("{\"count\":0,\"offset\":1,\"releases\":[]}",search));
  assert(!BrainzParseSearch("{\"count\":0,\"offset\":0,\"releases\":[{"+fields+"}]}",search));
  assert(!BrainzParseSearch("{\"count\":1,\"offset\":0,\"releases\":[{}]}",search));
  assert(!BrainzParseSearch("not-json",search));
  assert(!BrainzParseSearch(std::string(MaxBrainzResponse+1,'x'),search));
  const std::string track1="{\"position\":1,\"title\":\"First\",\"length\":120000,\"artist-credit\":[{\"name\":\"One\"}]}";
  const std::string track2="{\"position\":1,\"title\":\"Second\",\"length\":180000,\"artist-credit\":[{\"name\":\"One\"}]}";
  const std::string lookup="{"+fields+",\"media\":[{\"position\":1,\"track-count\":1,\"tracks\":["+track1+"]},{\"position\":2,\"track-count\":1,\"tracks\":["+track2+"]}]}";
  BrainzRelease release;
  assert(BrainzParseLookup(lookup,id,release));
  assert(release.releaseGroupMbid==group && release.album.year==2001 && release.album.discCount==2 && release.album.trackCount==2);
  assert(release.metadata.releaseMbid==id && release.metadata.releaseGroupMbid==group);
  assert(release.metadata.releaseDate=="2001-05" && release.metadata.firstReleaseDate=="1999");
  assert(release.metadata.primaryType=="Album" && release.metadata.labels=="Fixture Label");
  assert(release.metadata.artistMbids=="76df3287-6cda-33eb-8e9a-044b5e15ffde");
  assert(release.metadata.discCount==2 && release.metadata.trackCount==2);
  assert(!BrainzParseLookup(lookup,group,release));
  assert(!BrainzParseLookup("{"+fields+",\"media\":[]}",id,release));
  assert(BrainzHttpResult(200)==BrainzStatus::Found);
  assert(BrainzHttpResult(404)==BrainzStatus::Missing);
  assert(BrainzHttpResult(429)==BrainzStatus::Retry);
  assert(BrainzHttpResult(503)==BrainzStatus::Retry);
  assert(BrainzHttps::Search(false,local,search)==BrainzStatus::Disabled);
  assert(BrainzHttps::Lookup(false,id,release)==BrainzStatus::Disabled);
  assert(BrainzHttps::Lookup(true,id,release,[]{return true;})==BrainzStatus::Cancelled);
  assert(BrainzHttps::Lookup(true,"bad",release)==BrainzStatus::Invalid);
  std::puts("MUSIC_BRAINZ_POLICY=PASS");
}
