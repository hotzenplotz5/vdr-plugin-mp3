// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_EVENTS_H
#define VDR_MP3_MUSIC_EVENTS_H
#include "service.h"
#include <array>
#include <cstdint>
#include <atomic>
#include <mutex>
#include <cstring>
#include <cstddef>

namespace mp3audio {
class EventBus {
  static constexpr std::size_t Capacity=64;
  mutable std::mutex mutex;
  MP3PlaybackStateV1 state{};
  std::array<MP3EventV1,Capacity> pending{};
  std::size_t first=0,count=0;
  std::atomic<bool> ready{false};
  void Push(std::uint32_t kind) {
    if(++state.sequence==0) ++state.sequence;
    if(count==Capacity) { first=(first+1)%Capacity; --count; }
    auto &event=pending[(first+count)%Capacity];
    event.size=sizeof(event); event.kind=kind; event.state=state;
    ++count; ready.store(true);
  }
  template<std::size_t N> static void Copy(char (&out)[N],const char *in) {
    std::memset(out,0,N);
    if(in) std::strncpy(out,in,N-1);
  }
public:
  EventBus() { state.size=sizeof(state); }
  EventBus(const EventBus&)=delete;
  EventBus& operator=(const EventBus&)=delete;
  MP3PlaybackStateV1 Snapshot() const {
    std::lock_guard<std::mutex> lock(mutex);
    return state;
  }
  bool HasEvents() const { return ready.load(); }
  bool Take(MP3EventV1 &event) {
    std::lock_guard<std::mutex> lock(mutex);
    if(!count) return false;
    event=pending[first]; first=(first+1)%Capacity;
    --count; ready.store(count!=0);
    return true;
  }
  void Mode(std::uint32_t mode,int position) {
    std::lock_guard<std::mutex> lock(mutex);
    if(state.mode==mode) return;
    state.mode=mode; state.positionMs=position;
    if(mode==MP3_STATE_STOPPED || mode==MP3_STATE_STARTING) {
      state.trackId=0; state.positionMs=state.durationMs=0; state.stream=0;
      Copy(state.title,nullptr); Copy(state.artist,nullptr); Copy(state.filename,nullptr);
    }
    Push(MP3_EVENT_STATE);
  }
  void Track(std::int64_t id,const char *title,const char *artist,const char *filename,
             int duration,bool stream) {
    std::lock_guard<std::mutex> lock(mutex);
    state.mode=MP3_STATE_PLAYING;
    state.trackId=id; state.positionMs=0; state.durationMs=duration; state.stream=stream;
    Copy(state.title,title); Copy(state.artist,artist); Copy(state.filename,filename);
    Push(MP3_EVENT_TRACK);
  }
  void Queue(std::uint64_t revision,int selected,int total,bool loop,bool shuffle) {
    std::lock_guard<std::mutex> lock(mutex);
    if(state.queueRevision==revision && state.selected==selected && state.count==total &&
       state.loop==static_cast<unsigned>(loop) && state.shuffle==static_cast<unsigned>(shuffle)) return;
    state.queueRevision=revision; state.selected=selected; state.count=total;
    state.loop=loop; state.shuffle=shuffle;
    Push(MP3_EVENT_QUEUE);
  }
  void Seek(int position) {
    std::lock_guard<std::mutex> lock(mutex);
    state.positionMs=position;
    Push(MP3_EVENT_SEEK);
  }
  void Scan(std::uint32_t scan) {
    std::lock_guard<std::mutex> lock(mutex);
    state.scan=scan;
    if(scan>=MP3_SCAN_COMPLETE) ++state.libraryRevision; // partial scans can also commit
    Push(MP3_EVENT_SCAN);
  }
  void LyricsChanged() {
    std::lock_guard<std::mutex> lock(mutex);
    Push(MP3_EVENT_LYRICS);
  }
  void LibraryChanged() {
    std::lock_guard<std::mutex> lock(mutex);
    ++state.libraryRevision;
    Push(MP3_EVENT_LIBRARY);
  }
};
extern EventBus playbackEvents;
}
#endif
