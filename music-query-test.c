// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <unistd.h>
#include "music-query.h"
#include "music-service-catalog.h"
#include "music-service-artwork.h"

int main()
{
  using namespace mp3library;
  char path[]="/tmp/vdr-mp3-query-test-XXXXXX";
  int fd=mkstemp(path); assert(fd>=0); close(fd);
  Catalog catalog;
  assert(catalog.Open(path));
  Track t;
  t.source="local"; t.path="a.flac"; t.title="Grüße"; t.artist="Künstler";
  t.album="Sampler"; t.albumArtist="Various Artists"; t.genre="Jazz";
  t.number=2; t.disc=1;
  t.replayGain.trackGain=GainNumber(-6.25,false);
  t.replayGain.trackPeak=GainNumber(0.75,true);
  t.replayGain.albumGain=GainNumber(0,false);
  t.replayGain.albumPeak=GainNumber(1.25,true);
  assert(catalog.Upsert(t));
  t.path="b.flac"; t.artist="Other"; t.number=3; t.replayGain={};
  assert(catalog.Upsert(t));
  QueryWorker reader;
  const auto timeout=std::chrono::seconds(5);
  Query q;
  q.kind=Query::Kind::Albums;
  auto id=reader.Submit(path,q); assert(id);
  assert(reader.Wait(id,timeout) && reader.HasCompletion());
  QueryResult result;
  assert(reader.Take(id,result) && result.ok && result.groups.size()==1);
  assert(result.groups[0].count==2 && result.groups[0].artist=="Various Artists");
  assert(!reader.HasCompletion());
  for(const char *artist:{"Künstler","Other","Various Artists"}) {
    q.artist=artist;
    id=reader.Submit(path,q);assert(id && reader.Wait(id,timeout));
    assert(reader.Take(id,result) && result.ok && result.groups.size()==1);
    // Artist filtering selects whole releases, not just matching tracks.
    assert(result.groups[0].count==2 && result.groups[0].artworkTrack=="a.flac");
  }
  q.artist="not found";
  id=reader.Submit(path,q);assert(id && reader.Wait(id,timeout));
  assert(reader.Take(id,result) && result.ok && result.groups.empty());
  // Exercise the same external service adapter used by cPluginMp3.
  {
    ServiceCatalog service;
    MP3CatalogQueryV1 input{};
    input.size=sizeof(input); input.kind=MP3_CATALOG_ALBUMS; input.limit=1;
    MP3CatalogResultV1 response{};
    std::vector<MP3CatalogRowV1> rows;
    for(const char *artist:{"","Künstler","Other","Various Artists","not found"}) {
      std::strcpy(input.artist,artist);
      service.Submit(path,input);
      assert(input.status==MP3_CATALOG_ACCEPTED && input.requestId);
      const auto deadline=std::chrono::steady_clock::now()+timeout;
      while(!service.HasCompletion() && std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      assert(service.Take(response,rows));
      assert(response.requestId==input.requestId && response.status==MP3_CATALOG_ACCEPTED);
      if(std::strcmp(artist,"not found")==0) assert(rows.empty());
      else {
        assert(rows.size()==1 && rows[0].count==2);
        assert(rows[0].id==0 && !(rows[0].flags&MP3_CATALOG_ALBUM_ARTWORK_ID));
        assert(std::strcmp(rows[0].title,"Sampler")==0);
        assert(std::strcmp(rows[0].albumArtist,"Various Artists")==0);
        assert(std::strcmp(rows[0].path,"a.flac")==0);
      }
    }
    // The full release's native representative remains a.flac even when
    // filtering by Other (the artist on b.flac). No display/path roundtrip.
    input.flags=MP3_CATALOG_ALBUM_ARTWORK_ID;
    std::strcpy(input.artist,"Other");
    service.Submit(path,input);
    assert(input.status==MP3_CATALOG_ACCEPTED && input.requestId);
    const auto deadline=std::chrono::steady_clock::now()+timeout;
    while(!service.HasCompletion() && std::chrono::steady_clock::now()<deadline)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(service.Take(response,rows) && response.requestId==input.requestId);
    assert(response.status==MP3_CATALOG_ACCEPTED && rows.size()==1);
    assert(rows[0].count==2 && rows[0].id==1);
    assert(rows[0].flags&MP3_CATALOG_ALBUM_ARTWORK_ID);
    assert(response.flags&MP3_CATALOG_ALBUM_ARTWORK_ID);
    input.kind=MP3_CATALOG_TRACKS;
    service.Submit(path,input);
    assert(input.status==MP3_CATALOG_INVALID && !input.requestId);
    input.flags=0;
    input.kind=MP3_CATALOG_ARTISTS;
    service.Submit(path,input);
    assert(input.status==MP3_CATALOG_INVALID && !input.requestId);
    input={}; input.size=sizeof(input); input.kind=MP3_CATALOG_TRACK_BY_ID; input.limit=1;
    for(int64_t trackId:{1,2,999}) {
      input.trackId=trackId;
      service.Submit(path,input);
      assert(input.status==MP3_CATALOG_ACCEPTED && input.requestId);
      const auto exactDeadline=std::chrono::steady_clock::now()+timeout;
      while(!service.HasCompletion() && std::chrono::steady_clock::now()<exactDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      assert(service.Take(response,rows) && response.requestId==input.requestId);
      assert(response.status==MP3_CATALOG_ACCEPTED && response.kind==MP3_CATALOG_TRACK_BY_ID);
      assert(!(response.flags&MP3_CATALOG_MORE));
      if(trackId==999) assert(rows.empty());
      else {
        assert(rows.size()==1 && rows[0].id==trackId);
        assert(std::strcmp(rows[0].source,"local")==0);
        assert(std::strcmp(rows[0].path,trackId==1?"a.flac":"b.flac")==0);
      }
    }
    input.trackId=0; service.Submit(path,input);
    assert(input.status==MP3_CATALOG_INVALID && !input.requestId);
    input.trackId=2; input.limit=2; service.Submit(path,input);
    assert(input.status==MP3_CATALOG_INVALID && !input.requestId);
    input.limit=1; input.offset=1; service.Submit(path,input);
    assert(input.status==MP3_CATALOG_INVALID && !input.requestId);
    input.offset=0; std::strcpy(input.search,"Other"); service.Submit(path,input);
    assert(input.status==MP3_CATALOG_INVALID && !input.requestId);
    input.search[0]=0; input.flags=MP3_CATALOG_FAVORITES_ONLY; service.Submit(path,input);
    assert(input.status==MP3_CATALOG_INVALID && !input.requestId);
    input={}; input.size=sizeof(input); input.kind=MP3_CATALOG_TRACK_AUDIO; input.limit=1;
    for(int64_t trackId:{1,2}) {
      input.trackId=trackId; service.Submit(path,input);
      assert(input.status==MP3_CATALOG_ACCEPTED && input.requestId);
      const auto deadline=std::chrono::steady_clock::now()+timeout;
      while(!service.HasCompletion() && std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      assert(service.Take(response,rows) && rows.size()==1 && response.kind==MP3_CATALOG_TRACK_AUDIO);
      const auto &row=rows[0]; const unsigned mask=MP3_CATALOG_TRACK_GAIN|MP3_CATALOG_TRACK_PEAK|MP3_CATALOG_ALBUM_GAIN|MP3_CATALOG_ALBUM_PEAK;
      assert(row.id==trackId);
      if(trackId==1) {
        assert((row.flags&mask)==mask && row.disc==-6250 && row.number==0);
        assert(row.durationMs==750000 && row.count==1250000);
      } else assert(!(row.flags&mask) && row.disc==0 && row.number==0 && row.durationMs==0 && row.count==0);
    }
    service.Stop();
  }
  q.artist.clear();
  q.kind=Query::Kind::Tracks;
  q.album="Sampler"; q.albumArtist="Various Artists"; q.exactAlbumArtist=true;
  auto obsolete=reader.Submit(path,q); assert(obsolete);
  q.limit=1; q.offset=1;
  id=reader.Submit(path,q); assert(id && id!=obsolete);
  assert(reader.Wait(id,timeout));
  assert(!reader.Take(obsolete,result));
  assert(reader.Take(id,result) && result.ok && result.tracks.size()==1);
  assert(result.tracks[0].number==3);
  q.kind=Query::Kind::AlbumPlayback; q.source="local";
  id=reader.Submit(path,q); assert(id && reader.Wait(id,timeout));
  assert(reader.Take(id,result) && result.ok && result.tracks.size()==2);
  assert(result.tracks[0].number==2 && result.tracks[1].number==3);
  q.source.clear();
  id=reader.Submit(path,q); assert(id && reader.Wait(id,timeout));
  assert(reader.Take(id,result) && !result.ok);
  q=Query(); q.search="künstler";
  id=reader.Submit(path,q); assert(id && reader.Wait(id,timeout));
  assert(reader.Take(id,result) && result.ok && result.tracks.size()==1);
  assert(result.tracks[0].path=="a.flac");
  q.search="JAZZ";
  id=reader.Submit(path,q); assert(id && reader.Wait(id,timeout));
  assert(reader.Take(id,result) && result.ok && result.tracks.size()==2);
  q=Query(); q.favoritesOnly=true;
  assert(catalog.SetFavorite(1,true));
  id=reader.Submit(path,q); assert(id && reader.Wait(id,timeout));
  assert(reader.Take(id,result) && result.ok && result.tracks.size()==1 && result.tracks[0].favorite);
  assert(catalog.EditPlaylist(PlaylistEdit::Append,0,2,"Mix"));
  assert(catalog.EditPlaylist(PlaylistEdit::Append,0,1,"Mix"));
  q=Query(); q.kind=Query::Kind::Playlists;
  id=reader.Submit(path,q); assert(id && reader.Wait(id,timeout));
  assert(reader.Take(id,result) && result.ok && result.supportsPlaylists && result.groups.size()==1);
  q.kind=Query::Kind::PlaylistPlayback; q.playlistId=result.groups[0].id;
  id=reader.Submit(path,q); assert(id && reader.Wait(id,timeout));
  assert(reader.Take(id,result) && result.ok && result.tracks.size()==2 && result.tracks[0].id==2 && result.tracks[1].id==1);
  q=Query(); q.search="not found";
  id=reader.Submit(path,q); assert(id && reader.Wait(id,timeout));
  assert(reader.Take(id,result) && result.ok && result.tracks.empty());
  id=reader.Submit(path,q); assert(id);
  reader.Cancel(id);
  assert(!reader.Take(id,result) && !reader.HasCompletion());
  // Same title and album artist in a second source must not merge.
  // Source aliases are independent of cover track identity and page order.
  {
    Track duplicate=t; duplicate.source="/private/other"; duplicate.path="c.flac";
    duplicate.artist="Other"; duplicate.number=1; duplicate.genre="Rock";
    assert(catalog.Upsert(duplicate));
    ServiceCatalog service;
    MP3CatalogResultV1 response{};
    std::vector<MP3CatalogRowV1> rows;
    auto submit=[&](MP3CatalogQueryV1 &input) {
      service.Submit(path,input);
      assert(input.status==MP3_CATALOG_ACCEPTED && input.requestId);
      const auto deadline=std::chrono::steady_clock::now()+timeout;
      while(!service.HasCompletion() && std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      assert(service.Take(response,rows) && response.requestId==input.requestId);
      assert(response.status==MP3_CATALOG_ACCEPTED);
    };
    MP3CatalogQueryV1 input{};
    input.size=sizeof(input); input.kind=MP3_CATALOG_ALBUMS; input.limit=8;
    input.flags=MP3_CATALOG_ALBUM_SOURCE_ALIAS|MP3_CATALOG_ALBUM_ARTWORK_ID;
    submit(input);
    assert(rows.size()==2);
    std::string localAlias,otherAlias;
    for(const auto &row:rows) {
      assert(row.flags&MP3_CATALOG_ALBUM_SOURCE_ALIAS);
      assert(row.flags&MP3_CATALOG_ALBUM_ARTWORK_ID);
      assert(std::string(row.title)=="Sampler");
      assert(std::string(row.albumArtist)=="Various Artists");
      assert(ValidAlbumSourceAlias(row.source));
      if(row.count==2) { localAlias=row.source; assert(row.id==1); }
      else { assert(row.count==1); otherAlias=row.source; }
    }
    assert(localAlias==AlbumSourceAlias("local") && otherAlias==AlbumSourceAlias(duplicate.source));
    assert(localAlias!=otherAlias);
    auto albumQuery=input;
    MP3CatalogQueryV1 history{};history.size=sizeof(history);history.kind=MP3_CATALOG_TRACK_HISTORY;history.limit=1;history.trackId=1;
    submit(history);
    assert(rows.size()==1 && rows[0].id==1 && rows[0].path[0]==0 && !(rows[0].flags&MP3_CATALOG_LOCAL_SOURCE));
    assert(rows[0].flags&MP3_CATALOG_ALBUM_SOURCE_ALIAS);
    assert(std::string(rows[0].source)==localAlias && std::string(rows[0].album)=="Sampler" && std::string(rows[0].albumArtist)=="Various Artists");
    history.trackId=999;submit(history);assert(rows.empty());
    history.trackId=1;history.flags=MP3_CATALOG_ALBUM_ARTWORK_ID;service.Submit(path,history);
    assert(history.status==MP3_CATALOG_INVALID && !history.requestId);
    input=albumQuery;
    std::strcpy(input.genre,"Jazz"); submit(input);
    assert(rows.size()==1 && rows[0].count==2 && std::string(rows[0].source)==localAlias);
    std::strcpy(input.genre,"Rock"); submit(input);
    assert(rows.size()==1 && rows[0].count==1 && std::string(rows[0].source)==otherAlias);
    std::strcpy(input.artist,"Künstler"); submit(input); assert(rows.empty());
    input.artist[0]=0; input.genre[0]=0;
    input.flags|=MP3_CATALOG_RANDOM_ALBUMS; input.limit=1; submit(input);
    assert(rows.size()==1 && !(response.flags&MP3_CATALOG_MORE));
    assert(std::string(rows[0].source)==localAlias || std::string(rows[0].source)==otherAlias);
    input.offset=1; service.Submit(path,input);
    assert(input.status==MP3_CATALOG_INVALID && !input.requestId);
    input.offset=0; input.limit=8; submit(input);
    assert(rows.size()==2 && std::string(rows[0].source)!=std::string(rows[1].source));
    input={}; input.size=sizeof(input); input.kind=MP3_CATALOG_ARTISTS; input.limit=8;
    std::strcpy(input.genre,"Rock"); submit(input);
    assert(rows.size()==1 && std::string(rows[0].title)=="Other");
    input={}; input.size=sizeof(input); input.kind=MP3_CATALOG_TRACKS; input.limit=1;
    input.flags=MP3_CATALOG_EXACT_ALBUM_ARTIST|MP3_CATALOG_ALBUM_SOURCE_ALIAS;
    std::strcpy(input.album,"Sampler"); std::strcpy(input.albumArtist,"Various Artists");
    std::strcpy(input.source,localAlias.c_str());
    submit(input);
    assert(rows.size()==1 && rows[0].id==1 && response.flags&MP3_CATALOG_MORE);
    input.offset=1; submit(input);
    assert(rows.size()==1 && rows[0].id==2 && !(response.flags&MP3_CATALOG_MORE));
    input.offset=0; std::strcpy(input.source,otherAlias.c_str()); submit(input);
    assert(rows.size()==1 && std::string(rows[0].source)==duplicate.source);
    std::strcpy(input.source,AlbumSourceAlias("missing source").c_str()); submit(input);
    assert(rows.empty());
    std::strcpy(input.source,"/private/other");
    service.Submit(path,input); assert(input.status==MP3_CATALOG_INVALID && !input.requestId);
    // Direct metadata reads must finish without the VDR owner thread.
    input={}; input.size=sizeof(input); input.kind=MP3_CATALOG_ALBUMS; input.limit=8;
    service.SubmitDirect(path,input);
    assert(input.status==MP3_CATALOG_ACCEPTED && input.requestId);
    const auto directId=input.requestId;
    service.CancelDirect(directId+1);
    MP3CatalogReadTakeV1 direct{};
    std::vector<MP3CatalogRowV1> directRows(12);
    direct.size=sizeof(direct); direct.capacity=12; direct.requestId=directId;
    direct.rows=directRows.data();
    const auto directDeadline=std::chrono::steady_clock::now()+timeout;
    do {
      assert(!service.Take(response,rows));
      service.TakeDirect(direct);
      if(!direct.ready) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while(!direct.ready && std::chrono::steady_clock::now()<directDeadline);
    assert(direct.ready==1 && direct.result.status==MP3_CATALOG_ACCEPTED);
    assert(direct.result.requestId==directId && direct.result.count==2);
    assert(direct.result.rows==directRows.data() && !service.Busy());
    service.SubmitDirect(path,input); assert(input.requestId);
    service.CancelDirect(input.requestId); assert(!service.Busy());
    direct.requestId=input.requestId; service.TakeDirect(direct); assert(direct.ready==2);
    input.kind=MP3_CATALOG_TRACK_AUDIO; input.limit=1; input.trackId=1;
    service.SubmitDirect(path,input); assert(input.status==MP3_CATALOG_INVALID && !input.requestId);
    // Exact private source reads use a separate direct submit and configured roots.
    service.SetSources({{"local","/srv/music"}});
    auto sourceRead=[&](unsigned kind,int64_t trackId) {
      input={};input.size=sizeof(input);input.kind=kind;input.limit=1;input.trackId=trackId;
      service.SubmitSourceDirect(path,input);
      assert(input.status==MP3_CATALOG_ACCEPTED && input.requestId);
      direct.requestId=input.requestId;
      const auto deadline=std::chrono::steady_clock::now()+timeout;
      do {
        assert(!service.Take(response,rows));
        service.TakeDirect(direct);
        if(!direct.ready)std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }while(!direct.ready&&std::chrono::steady_clock::now()<deadline);
      assert(direct.ready==1&&direct.result.status==MP3_CATALOG_ACCEPTED&&direct.result.kind==kind);
    };
    sourceRead(MP3_CATALOG_TRACK_BY_ID,1);
    assert(direct.result.count==1&&directRows[0].id==1&&std::string(directRows[0].source)=="/srv/music"&&std::string(directRows[0].path)=="a.flac");
    assert((directRows[0].flags&MP3_CATALOG_LOCAL_SOURCE)&&(direct.result.flags&MP3_CATALOG_LOCAL_SOURCE));
    sourceRead(MP3_CATALOG_TRACK_AUDIO,1);
    assert(direct.result.count==1&&(directRows[0].flags&MP3_CATALOG_LOCAL_SOURCE)&&directRows[0].disc==-6250&&directRows[0].durationMs==750000);
    sourceRead(MP3_CATALOG_TRACK_BY_ID,3);
    assert(direct.result.count==1&&!directRows[0].source[0]&&!directRows[0].path[0]&&!(directRows[0].flags&MP3_CATALOG_LOCAL_SOURCE));
    sourceRead(MP3_CATALOG_TRACK_AUDIO,999);
    assert(direct.result.count==0);
    service.SubmitSourceDirect(path,input);assert(input.requestId);
    service.CancelDirect(input.requestId);assert(!service.Busy());
    direct.requestId=input.requestId;service.TakeDirect(direct);assert(direct.ready==2);
    std::puts("direct exact source and ReplayGain, missing/unconfigured identity and cancellation passed");
    MP3CatalogHistoryBatchV1 batch{};
    batch.size=sizeof(batch);batch.count=3;batch.trackIds[0]=2;batch.trackIds[1]=999;batch.trackIds[2]=1;
    service.SubmitHistoryDirect(path,batch);assert(batch.status==MP3_CATALOG_ACCEPTED&&batch.requestId);
    direct.requestId=batch.requestId;
    const auto batchDeadline=std::chrono::steady_clock::now()+timeout;
    do {
      assert(!service.Take(response,rows));
      service.TakeDirect(direct);
      if(!direct.ready)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }while(!direct.ready&&std::chrono::steady_clock::now()<batchDeadline);
    assert(direct.ready==1&&direct.result.kind==MP3_CATALOG_TRACK_HISTORY_BATCH&&direct.result.status==MP3_CATALOG_ACCEPTED);
    assert(direct.result.count==2&&directRows[0].id==2&&directRows[1].id==1);
    for(unsigned i=0;i<direct.result.count;++i)
      assert(!directRows[i].path[0]&&std::string(directRows[i].source)==localAlias&&
        !(directRows[i].flags&MP3_CATALOG_LOCAL_SOURCE));
    assert(!service.Busy());
    batch.trackIds[1]=2;service.SubmitHistoryDirect(path,batch);
    assert(batch.status==MP3_CATALOG_INVALID&&!batch.requestId);
    std::puts("ordered batch history, missing identity and no native source disclosure passed");
    service.Stop();
    Query playback; playback.kind=Query::Kind::AlbumPlayback;
    playback.source=localAlias; playback.album="Sampler"; playback.albumArtist="Various Artists";
    playback.exactAlbumArtist=true; playback.opaqueAlbumSource=true;
    id=reader.Submit(path,playback); assert(id && reader.Wait(id,timeout));
    assert(reader.Take(id,result) && result.ok && result.tracks.size()==2);
    assert(result.tracks[0].source=="local" && result.tracks[1].source=="local");
    playback.source=otherAlias;
    id=reader.Submit(path,playback); assert(id && reader.Wait(id,timeout));
    assert(reader.Take(id,result) && result.ok && result.tracks.size()==1 && result.tracks[0].source==duplicate.source);
    playback.source=AlbumSourceAlias("missing source");
    id=reader.Submit(path,playback); assert(id && reader.Wait(id,timeout));
    assert(reader.Take(id,result) && result.ok && result.tracks.empty());
  }
  // The private artwork lookup reads exactly one identity and its source
  // projection, not the public/native full track metadata query.
  {
    Query cover;cover.kind=Query::Kind::ArtworkTrack;cover.trackId=1;cover.limit=1;
    id=reader.Submit(path,cover);assert(id&&reader.Wait(id,timeout));
    assert(reader.Take(id,result)&&result.ok&&result.tracks.size()==1);
    const auto &row=result.tracks[0];
    assert(row.id==1&&row.source=="local"&&row.path=="a.flac");
    assert(row.title.empty()&&row.album.empty()&&!row.favorite&&!row.replayGain.trackGain.valid);
    cover.trackId=999;
    id=reader.Submit(path,cover);assert(id&&reader.Wait(id,timeout));
    assert(reader.Take(id,result)&&result.ok&&result.tracks.empty());
    cover.trackId=0;
    id=reader.Submit(path,cover);assert(id&&reader.Wait(id,timeout));
    assert(reader.Take(id,result)&&!result.ok&&result.tracks.empty());
    std::puts("private artwork primary-key source projection passed");
  }
  // Reusing the artwork reader must not retain an old transaction, schema
  // or inode. Exercise committed writes and a database replaced at the same
  // path without restarting the worker.
  {
    char original[]="/tmp/vdr-mp3-artwork-reader-XXXXXX";
    char replacement[]="/tmp/vdr-mp3-artwork-replace-XXXXXX";
    int descriptor=mkstemp(original);assert(descriptor>=0);close(descriptor);
    descriptor=mkstemp(replacement);assert(descriptor>=0);close(descriptor);
    QueryWorker artworkReader;
    Catalog writer;
    Track first=t;first.source="initial";first.path="cover.flac";
    assert(writer.Open(original)&&writer.Upsert(first));
    Query cover;cover.kind=Query::Kind::ArtworkTrack;cover.trackId=1;cover.limit=1;
    auto read=[&]{
      const auto request=artworkReader.Submit(original,cover);
      assert(request&&artworkReader.Wait(request,timeout)&&artworkReader.Take(request,result));
    };
    read();assert(result.ok&&result.tracks.size()==1&&result.tracks[0].source=="initial");
    Track second=first;second.path="second.flac";
    assert(writer.Upsert(second)); // no lingering reader lock
    cover.trackId=2;read();assert(result.ok&&result.tracks.size()==1&&result.tracks[0].path=="second.flac");
    writer.Close();
    assert(writer.Open(replacement));
    first.source="replacement";assert(writer.Upsert(first));writer.Close();
    assert(rename(replacement,original)==0);
    cover.trackId=1;read();assert(result.ok&&result.tracks.size()==1&&result.tracks[0].source=="replacement");
    cover.trackId=2;read();assert(result.ok&&result.tracks.empty());
    assert(unlink(original)==0);
    cover.trackId=1;read();assert(!result.ok&&result.tracks.empty());
    artworkReader.Stop();
    std::puts("artwork reader committed write, replacement and removal passed");
  }
  // External artwork completion and cancellation without a VDR owner tick.
  {
    ServiceArtwork artwork;
    MP3CatalogArtworkV1 submit{};
    submit.size=sizeof(submit);submit.trackId=1;
    artwork.Submit(path,submit,true);
    assert(submit.status==MP3_CATALOG_ACCEPTED && submit.requestId);
    MP3CatalogArtworkReadTakeV1 take{};
    std::vector<unsigned char> png(MaxArtworkBytes);
    take.size=sizeof(take);take.capacity=png.size();take.png=png.data();
    take.trackId=1;take.requestId=submit.requestId;
    artwork.CancelDirect(submit.requestId+1);
    MP3CatalogArtworkResultV1 legacy{};
    std::vector<unsigned char> legacyBytes;
    const auto deadline=std::chrono::steady_clock::now()+timeout;
    do {
      assert(!artwork.TakeLegacy(legacy,legacyBytes));
      artwork.TakeDirect(take);
      if(!take.ready)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }while(!take.ready && std::chrono::steady_clock::now()<deadline);
    // No configured source root: never read an arbitrary file.
    assert(take.ready==1 && take.status==MP3_CATALOG_FAILED && !take.bytes);
    artwork.Submit(path,submit,true);assert(submit.requestId);
    artwork.CancelDirect(submit.requestId);take.requestId=submit.requestId;
    artwork.TakeDirect(take);assert(take.ready==2);
    artwork.Submit(path,submit,false);assert(submit.requestId);
    const auto legacyDeadline=std::chrono::steady_clock::now()+timeout;
    while(!artwork.TakeLegacy(legacy,legacyBytes) && std::chrono::steady_clock::now()<legacyDeadline)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(legacy.requestId==submit.requestId && legacy.status==MP3_CATALOG_FAILED);
    artwork.Stop();
    std::puts("direct artwork ownership, source rejection and cancellation passed");
  }
  // Hold an exclusive lock on the catalog. Exercise cancellation during
  // connection setup, not just a progress callback inside SELECT.
  catalog.Close();
  sqlite3 *locker=nullptr;
  assert(sqlite3_open(path,&locker)==SQLITE_OK);
  assert(sqlite3_exec(locker,"BEGIN EXCLUSIVE",nullptr,nullptr,nullptr)==SQLITE_OK);
  int checks=0;
  Catalog blocked;
  assert(!blocked.OpenReadOnly(path,[](void *arg)->int {
    return ++*static_cast<int*>(arg)>=3;
  },&checks));
  assert(checks==3 && !blocked.Error().empty());
  // A second catalog remains available even while the first is locked.
  char other[]="/tmp/vdr-mp3-query-other-XXXXXX";
  fd=mkstemp(other); assert(fd>=0); close(fd);
  assert(catalog.Open(other)); assert(catalog.Upsert(t)); catalog.Close();
  obsolete=reader.Submit(path,q); assert(obsolete);
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  const auto start=std::chrono::steady_clock::now();
  q=Query();
  id=reader.Submit(other,q); assert(id && reader.Wait(id,timeout));
  assert(!reader.Take(obsolete,result));
  assert(reader.Take(id,result) && result.ok && result.tracks.size()==1);
  std::printf("superseded locked catalog query recovery elapsed_ms=%lld\n",static_cast<long long>(
    std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count()));
  assert(sqlite3_exec(locker,"ROLLBACK",nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(locker); unlink(other); unlink(path);
  id=reader.Submit(path,q); assert(id && reader.Wait(id,timeout));
  assert(reader.Take(id,result) && !result.ok && !result.error.empty());
  assert(access(path,F_OK)!=0);
  reader.Stop();
  assert(!reader.Submit(path,q));
  std::puts("music query worker test passed");
}
