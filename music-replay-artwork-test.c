// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include "music-replay-artwork.h"

int main(int argc,char **argv) {
  using namespace mp3library;
  assert(argc==2);
  char tmp[]="/tmp/vdr-mp3-replay-artwork-test-XXXXXX";
  assert(mkdtemp(tmp));
  const std::string root=tmp;
  std::ofstream(root+"/song.mp3").put('x');
  std::ifstream in(argv[1],std::ios::binary);
  std::ofstream out(root+"/cover.png",std::ios::binary);
  out<<in.rdbuf(); out.close(); assert(out.good());
  ReplayArtworkWorker worker;
  auto obsolete=worker.Submit(root,"song.mp3");
  assert(obsolete);
  auto id=worker.Submit(root,"song.mp3");
  assert(id && id!=obsolete);
  assert(worker.Wait(id,std::chrono::seconds(10)));
  ReplayArtworkResult result;
  assert(!worker.Take(obsolete,result));
  assert(worker.Take(id,result) && result.mpeg.size()>4);
  assert(result.mpeg[0]==0 && result.mpeg[1]==0 && result.mpeg[2]==1 && result.mpeg[3]==0xb3);
  const auto cancelled=worker.Submit(root,"song.mp3");
  worker.Cancel(cancelled);
  assert(!worker.Take(cancelled,result));
  id=worker.Submit(root,"missing.mp3");
  assert(worker.Wait(id,std::chrono::seconds(10)));
  assert(worker.Take(id,result) && result.mpeg.empty());
  worker.Stop();
  assert(!worker.Submit(root,"song.mp3"));
  assert(unlink((root+"/song.mp3").c_str())==0);
  assert(unlink((root+"/cover.png").c_str())==0);
  assert(rmdir(root.c_str())==0);
  std::puts("music replay artwork worker conversion and cancellation passed");
}
