// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include "music-path.h"
int main() {
  std::string dir,name;
  assert(mp3library::SplitTrackPath("Grüße.flac",dir,name) && dir.empty() && name=="Grüße.flac");
  assert(mp3library::SplitTrackPath("Album/CD 2/Titel.mp3",dir,name) && dir=="Album/CD 2" && name=="Titel.mp3");
  for(const char *bad: {"","/file","../file","a/../file","a/./file","a//file","a/","."})
    assert(!mp3library::SplitTrackPath(bad,dir,name));
  assert(!mp3library::SplitTrackPath(std::string("a\0b",3),dir,name));
  std::puts("music catalog path test passed");
}
