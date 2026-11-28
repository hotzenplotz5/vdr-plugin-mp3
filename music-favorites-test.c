// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <unistd.h>
#include "music-favorites.h"

int main() {
  using namespace mp3library;
  char path[]="/tmp/vdr-mp3-favorites-test-XXXXXX";
  int fd=mkstemp(path); assert(fd>=0); close(fd);
  Catalog catalog;
  assert(catalog.Open(path));
  Track t; t.source="local"; t.path="a.flac"; t.title="A";
  assert(catalog.Upsert(t)); catalog.Close();
  FavoriteWorker worker;
  assert(worker.Submit(path,1,true));
  assert(!worker.Submit(path,1,false)); // no accepted write is superseded
  assert(worker.Wait(std::chrono::seconds(5)));
  FavoriteResult result;
  assert(worker.Take(result) && result.id==1 && result.favorite && result.ok);
  assert(catalog.OpenReadOnly(path));
  std::vector<Track> tracks;
  assert(catalog.List("","","","","",10,0,tracks,nullptr,false,true) && tracks.size()==1);
  catalog.Close();
  assert(worker.Submit(path,999,false));
  assert(worker.Wait(std::chrono::seconds(5)) && worker.Take(result) && !result.ok);
  assert(worker.SubmitPlaylist(path,PlaylistEdit::Append,0,1,"Mix"));
  assert(worker.Wait(std::chrono::seconds(5)) && worker.Take(result) && result.ok && result.playlist);
  assert(worker.Submit(path,1,false));
  worker.Stop(); // accepted write is drained, even without taking the result
  assert(worker.Take(result) && result.ok && !result.favorite);
  assert(!worker.Submit(path,1,true));
  assert(catalog.OpenReadOnly(path));
  assert(catalog.List("","","","","",10,0,tracks,nullptr,false,true) && tracks.empty());
  catalog.Close(); unlink(path);
  std::puts("music favorites worker test passed");
}
