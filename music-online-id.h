// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_ONLINE_ID_H
#define VDR_MP3_MUSIC_ONLINE_ID_H

#include <string>

namespace mp3library {
// A release MBID is an opaque UUID, not a title or a release-group ID.
// Reject malformed/nil identifiers before constructing any provider URL.
inline std::string NormalizeReleaseMbid(std::string value) {
  if(value.size()!=36) return "";
  bool nonzero=false;
  for(std::size_t i=0;i<value.size();++i) {
    char &ch=value[i];
    if(i==8 || i==13 || i==18 || i==23) {
      if(ch!='-') return "";
      continue;
    }
    if(ch>='A' && ch<='F') ch=static_cast<char>(ch-'A'+'a');
    if(!((ch>='0' && ch<='9') || (ch>='a' && ch<='f'))) return "";
    if(ch!='0') nonzero=true;
  }
  return nonzero?value:"";
}
// Fixed provider origin; a local tag never supplies a host or path.
// Network transport, cache and opt-in policy are separate from identity.
inline std::string ReleaseFrontCoverUrl(const std::string &mbid) {
  const auto id=NormalizeReleaseMbid(mbid);
  return id.empty()?"":"https://coverartarchive.org/release/"+id+"/front-500";
}
}
#endif
