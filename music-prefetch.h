// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_PREFETCH_H
#define VDR_MP3_MUSIC_PREFETCH_H
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

namespace mp3library {
// Single speculative resource, with ownership transferred only after Prepare
// finishes. Never invoke resource preparation or retire a prepared resource
// while holding the mutex. Caller must keep its source dependencies alive
// until Stop joins; cancellation cannot interrupt blocked filesystem calls.
template<class T> class PrefetchWorker {
  struct Slot {
    std::uint64_t sequence=0,generation=0;
    int index=-1;
    std::unique_ptr<T> object;
  };
  const std::function<bool(T&)> prepare;
  std::mutex mutex;
  std::condition_variable changed;
  std::thread worker;
  Slot pending,ready;
  std::uint64_t latest=0;
  bool stopping=false;
  bool Stale() const { return ready.object && ready.sequence!=latest; }
  void Run() {
    for(;;) {
      Slot job,retired;
      {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock,[&]{return stopping || pending.object || Stale();});
        if(stopping) return;
        if(Stale()) retired=std::move(ready);
        if(pending.object) job=std::move(pending);
      }
      retired.object.reset();
      if(!job.object) continue;
      bool ok=false;
      try { ok=prepare(*job.object); } catch(...) {}
      {
        std::lock_guard<std::mutex> guard(mutex);
        if(!stopping && ok && job.sequence==latest) ready=std::move(job);
      }
      changed.notify_all();
      // Unaccepted/failed resource destruction belongs to this worker.
    }
  }
public:
  explicit PrefetchWorker(std::function<bool(T&)> fn):prepare(std::move(fn)) {}
  ~PrefetchWorker() { Stop(); }
  PrefetchWorker(const PrefetchWorker&)=delete;
  PrefetchWorker& operator=(const PrefetchWorker&)=delete;
  bool Submit(std::uint64_t generation,int index,std::unique_ptr<T> object) {
    if(!object || index<0) return false;
    Slot abandoned;
    {
      std::lock_guard<std::mutex> guard(mutex);
      if(stopping) return false;
      if(!worker.joinable()) {
        try { worker=std::thread([this]{Run();}); } catch(...) { return false; }
      }
      abandoned=std::move(pending);
      if(++latest==0) ++latest;
      pending.sequence=latest;
      pending.generation=generation;
      pending.index=index;
      pending.object=std::move(object);
    }
    changed.notify_all();
    // Pending objects have not been prepared; only the worker owns I/O.
    return true;
  }
  void Cancel() {
    Slot abandoned;
    {
      std::lock_guard<std::mutex> guard(mutex);
      if(++latest==0) ++latest;
      abandoned=std::move(pending);
    }
    changed.notify_all();
  }
  std::unique_ptr<T> Take(std::uint64_t generation,int index) {
    std::lock_guard<std::mutex> guard(mutex);
    if(!ready.object || Stale() || ready.generation!=generation || ready.index!=index) return nullptr;
    return std::move(ready.object);
  }
  // Only used in isolated tests, never by the audio player or OSD.
  bool Wait(std::uint64_t generation,int index,std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex);
    return changed.wait_for(lock,timeout,[&]{return ready.object && !Stale() &&
       ready.generation==generation && ready.index==index;});
  }
  void Stop() {
    {
      std::lock_guard<std::mutex> guard(mutex);
      stopping=true;
    }
    changed.notify_all();
    if(worker.joinable()) worker.join();
    pending=Slot(); ready=Slot();
  }
};
}
#endif
