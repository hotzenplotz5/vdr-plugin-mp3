// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-events.h"
#include <cassert>
#include <cstdio>
#include <thread>
int main() {
  mp3audio::EventBus bus;
  assert(!bus.HasEvents());
  bus.Queue(1,1,2,false,false);
  bus.Queue(1,1,2,false,false);
  bus.Mode(MP3_STATE_STARTING,0);
  bus.Track(42,"Title","Artist","/test.flac",2000,false);
  bus.Seek(1000);
  bus.Mode(MP3_STATE_PAUSED,1000);
  bus.Scan(MP3_SCAN_RUNNING);
  bus.Scan(MP3_SCAN_COMPLETE);
  bus.LibraryChanged();
  auto s=bus.Snapshot();
  assert(s.trackId==42 && s.positionMs==1000 && s.libraryRevision==2 && s.sequence==8);
  MP3EventV1 e{};
  for(unsigned n=1;n<=8;++n) { assert(bus.Take(e)); assert(e.state.sequence==n); }
  assert(!bus.Take(e) && !bus.HasEvents());
  std::thread worker([&]{ for(int i=0;i<100;++i) bus.Seek(i); });
  worker.join();
  unsigned n=0;
  while(bus.Take(e)) { assert(e.state.sequence==45+n); ++n; }
  assert(n==64 && bus.Snapshot().sequence==108 && !bus.HasEvents());
  bus.Mode(MP3_STATE_STOPPED,2000);
  assert(bus.Snapshot().trackId==0 && bus.Snapshot().filename[0]==0);
  const auto before=bus.Snapshot().sequence;
  bus.LyricsChanged();
  assert(bus.Take(e) && e.state.sequence==before); // stopped event
  assert(bus.Take(e) && e.kind==MP3_EVENT_LYRICS && e.state.sequence==before+1);
  std::puts("native event queue ordering, coalescing, overflow and snapshot passed");
}
