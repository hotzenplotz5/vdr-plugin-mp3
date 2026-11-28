// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-scanner.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <cstdlib>

int main() {
  char tmp[]="/tmp/vdr-mp3-scanner-test-XXXXXX";
  assert(mkdtemp(tmp));
  std::string root=tmp;
  assert(mkdir((root+"/album").c_str(),0700)==0);
  std::ofstream(root+"/album/01.flac")<<"audio";
  std::ofstream(root+"/cover.jpg")<<"image";
  assert(symlink("album",(root+"/link").c_str())==0);
  mp3library::Catalog c; assert(c.Open(":memory:"));
  mp3library::Scanner scanner(c);
  auto probe=[](const std::string &path,mp3library::Track &t) {
    if(path.size()<5 || path.substr(path.size()-5)!=".flac") return mp3library::ProbeResult::Skip;
    t.title="Grüße"; t.artist="Künstler"; t.durationMs=42;
    return mp3library::ProbeResult::Track;
  };
  using mp3library::ScanResult;
  assert(scanner.Scan("nas",root,probe)==ScanResult::Complete);
  assert(scanner.Stats().indexed==1 && scanner.Stats().visited==2);
  sqlite3_int64 count=0; assert(c.Count(count) && count==1);
  std::vector<mp3library::Track> rows;
  assert(c.List("nas","","","","",10,0,rows) && rows.size()==1);
  assert(rows[0].path=="album/01.flac" && rows[0].size==5);
  assert(scanner.Scan("nas",root,probe)==ScanResult::Complete);
  assert(c.Count(count) && count==1);
  assert(scanner.Scan("nas",root+"/missing",probe)==ScanResult::Unavailable);
  assert(c.Count(count) && count==1);
  assert(scanner.Scan("nas",root,probe,[]{return true;})==ScanResult::Cancelled);
  assert(c.Count(count) && count==1);
  std::ofstream(root+"/album/02.flac")<<"audio";
  bool stop=false;
  auto cancelling=[&](const std::string &path,mp3library::Track &t) {
    auto result=probe(path,t); stop=true; return result;
  };
  assert(scanner.Scan("nas",root,cancelling,[&]{return stop;})==ScanResult::Cancelled);
  assert(c.Count(count) && count==1);
  assert(scanner.Scan("nas",root,[](const std::string&,mp3library::Track&){return mp3library::ProbeResult::Error;})==ScanResult::Error);
  assert(c.Count(count) && count==1);
  assert(unlink((root+"/album/01.flac").c_str())==0);
  assert(scanner.Scan("nas",root,probe)==ScanResult::Complete);
  assert(c.Count(count) && count==2); // no automatic destructive reconciliation
  assert(unlink((root+"/album/02.flac").c_str())==0);
  assert(unlink((root+"/cover.jpg").c_str())==0);
  assert(unlink((root+"/link").c_str())==0);
  assert(rmdir((root+"/album").c_str())==0);
  assert(rmdir(root.c_str())==0);
  std::puts("music scanner smoke test passed");
}
