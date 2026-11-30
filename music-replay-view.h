// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_REPLAY_VIEW_H
#define VDR_MP3_MUSIC_REPLAY_VIEW_H
namespace mp3library {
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
