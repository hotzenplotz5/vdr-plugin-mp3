// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_PATH_H
#define VDR_MP3_MUSIC_PATH_H
#include <string>

namespace mp3library {
// Catalog paths are relative to an exact configured source. Pure lexical
// validation is safe on the OSD thread; canonical checks belong to decoders.
inline bool SplitTrackPath(const std::string &path,std::string &dir,std::string &name) {
  dir.clear(); name.clear();
  if(path.empty() || path.front()=='/' || path.find('\0')!=std::string::npos) return false;
  std::size_t start=0;
  for(;;) {
    const std::size_t end=path.find('/',start);
    const std::string part=path.substr(start,end==std::string::npos?end:end-start);
    if(part.empty() || part=="." || part=="..") return false;
    if(end==std::string::npos) {
      name=part;
      if(start) dir=path.substr(0,start-1);
      return true;
    }
    start=end+1;
  }
}
}
#endif
