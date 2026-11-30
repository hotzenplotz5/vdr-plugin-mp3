// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-identify-catalog.h"
#include <cassert>
#include <cstdio>
using namespace mp3library;
int main(){
  Catalog db;assert(db.Open(":memory:"));
  Track t;t.source="/local";t.path="album/1.flac";t.album="Album";t.albumArtist="Various Artists";
  t.artist="One";t.title="First";t.disc=1;t.number=1;t.year=2000;t.durationMs=100000;
  assert(db.Upsert(t));
  t.path="album/2.flac";t.title="Second";t.artist="Two";t.disc=2;assert(db.Upsert(t));
  t.source="/other";assert(db.Upsert(t));
  AlbumIdentificationInput input;
  assert(LoadAlbumIdentification(db,1,input));
  assert(input.key.source=="/local"&&input.key.artist=="Various Artists"&&input.album.discCount==2&&input.album.trackCount==2);
  assert(input.album.tracks[1].artist=="Two");
  assert(!LoadAlbumIdentification(db,999,input));
  t.source="/local";t.year=2001;assert(db.Upsert(t));
  assert(LoadAlbumIdentification(db,1,input)&&input.album.discCount==0&&input.album.year==0);
  AutoAlbumCooldown cooldown;
  const auto now=std::chrono::steady_clock::now();
  assert(cooldown.Admit(input.key,now));
  assert(!cooldown.Admit(input.key,now+std::chrono::minutes(9)));
  auto other=input.key;other.source="/other";
  assert(cooldown.Admit(other,now));
  assert(cooldown.Admit(input.key,now+std::chrono::minutes(10)));
  std::puts("MUSIC_IDENTIFY_CATALOG=PASS");
}
