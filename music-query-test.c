// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <unistd.h>
#include "music-query.h"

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
  assert(catalog.Upsert(t));
  t.path="b.flac"; t.artist="Other"; t.number=3;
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
  catalog.Close(); unlink(path);
  id=reader.Submit(path,q); assert(id && reader.Wait(id,timeout));
  assert(reader.Take(id,result) && !result.ok && !result.error.empty());
  assert(access(path,F_OK)!=0);
  reader.Stop();
  assert(!reader.Submit(path,q));
  std::puts("music query worker test passed");
}
