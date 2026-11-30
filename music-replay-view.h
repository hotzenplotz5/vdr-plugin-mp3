// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_REPLAY_VIEW_H
#define VDR_MP3_MUSIC_REPLAY_VIEW_H
#include <string>
namespace mp3library {
// Container/extension label, not a claim about the decoder or codec.
inline std::string ReplayFileFormat(const std::string &name) {
  const auto dot=name.find_last_of('.');
  if(dot==std::string::npos || dot==0 || dot+1==name.size())return {};
  std::string ext=name.substr(dot+1);
  if(ext.size()>8)return {};
  for(char &c:ext) {if(c>='a' && c<='z')c=static_cast<char>(c-'a'+'A');}
  for(const char *known:{"MP3","MP2","FLAC","OGG","OGA","OPUS","WAV","AIFF","AIF","AAC","M4A","WMA","APE","ALAC","WV"})
    if(ext==known)return ext;
  return {};
}
inline int InitialReplayView(int configured,bool remember,int last,bool lyrics) {
  const int view=remember && last>=0 && last<=2?last:configured;
  return view<0 || view>2 || (view==1 && !lyrics)?0:view;
}
inline int NextReplayView(int view,bool lyrics) {
  const int next=view<0 || view>2?0:(view+1)%3;
  return next==1 && !lyrics?2:next;
}
}
#endif
