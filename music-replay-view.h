// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_REPLAY_VIEW_H
#define VDR_MP3_MUSIC_REPLAY_VIEW_H
#include <string>
#include <algorithm>
namespace mp3library {
// A stable two-row remote-control focus grid. Disabled cells are skipped.
enum ReplayButton { Previous, SeekBack, PlayPause, Stop, SeekForward, Next,
  ViewPlayer, ViewLyrics, ViewCover, Music, Repeat, Shuffle, ReplayButtonCount };
inline bool ReplayButtonEnabled(int index,bool lyrics,bool stream) {
  return index>=0 && index<ReplayButtonCount && (lyrics || index!=ViewLyrics) &&
    (!stream || (index!=SeekBack && index!=SeekForward && index!=PlayPause));
}
inline int MoveReplayFocus(int focus,int dx,int dy,bool lyrics,bool stream) {
  constexpr int columns=6;
  if(!ReplayButtonEnabled(focus,lyrics,stream))focus=Stop;
  const int row=focus/columns,col=focus%columns;
  if(dy) {
    const int target=std::max(0,std::min(1,row+dy))*columns;
    for(int distance=0;distance<columns;++distance) {
      if(col-distance>=0 && ReplayButtonEnabled(target+col-distance,lyrics,stream))
        return target+col-distance;
      if(distance && col+distance<columns && ReplayButtonEnabled(target+col+distance,lyrics,stream))
        return target+col+distance;
    }
  } else if(dx) {
    for(int distance=1;distance<columns;++distance) {
      const int next=row*columns+(col+columns+dx*distance)%columns;
      if(ReplayButtonEnabled(next,lyrics,stream))return next;
    }
  }
  return focus;
}
struct ModernTypography {int body,title,gap,margin;};
inline ModernTypography ModernType(int width,int height) {
  const int body=std::max(8,std::min(height/16,width/22));
  return {body,body*3/2,std::max(1,body/8),std::max(8,width/25)};
}
// UTF-8 codepoint-safe truncation to fit a measured pixel width.
template<class Measure> std::string FitReplayText(const std::string &value,int width,Measure measure) {
  if(width<=0)return {};
  if(measure(value)<=width)return value;
  const std::string ellipsis="\xE2\x80\xA6";
  if(measure(ellipsis)>width)return {};
  std::size_t end=value.size();
  while(end>0) {
    --end;
    while(end>0 && (static_cast<unsigned char>(value[end])&0xc0)==0x80)--end;
    auto candidate=value.substr(0,end)+ellipsis;
    if(measure(candidate)<=width)return candidate;
  }
  return ellipsis;
}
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
