// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_WORKER_H
#define VDR_MP3_MUSIC_WORKER_H

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <exception>

namespace mp3library {
// Start/Stop are owner-thread operations. Status and Cancel are thread-safe.
// Jobs must cooperate with cancellation; filesystem calls may still block.
class Worker {
public:
  enum class State { Idle, Running, Complete, Cancelled, Failed };
  struct Snapshot {
    State state=State::Idle;
    std::string detail;
  };
  using Job=std::function<Snapshot(const std::atomic<bool>&)>;
  using Observer=std::function<void(const Snapshot&)>;
private:
  mutable std::mutex mutex;
  std::atomic<bool> cancelled{false};
  std::thread thread;
  Snapshot snapshot;
  void Set(State state,const std::string &detail,const Observer &observer) {
    Snapshot current;
    {
      std::lock_guard<std::mutex> lock(mutex);
      snapshot.state=state; snapshot.detail=detail;
      current=snapshot;
    }
    // Internal producer notification only; no external service on this worker.
    if(observer) try { observer(current); } catch(...) {}
  }
public:
  Worker()=default;
  ~Worker() { Stop(); }
  Worker(const Worker&)=delete;
  Worker& operator=(const Worker&)=delete;
  Snapshot Status() const {
    std::lock_guard<std::mutex> lock(mutex);
    return snapshot;
  }
  bool Start(Job job,Observer observer=Observer()) {
    if(!job || Status().state==State::Running) return false;
    if(thread.joinable()) thread.join();
    cancelled.store(false);
    Set(State::Running,"",observer);
    try {
      thread=std::thread([this,job,observer] {
        try {
          Snapshot result=job(cancelled);
          if(result.state!=State::Complete && result.state!=State::Cancelled && result.state!=State::Failed)
            Set(State::Failed,"invalid worker result",observer);
          else Set(result.state,result.detail,observer);
        } catch(const std::exception &e) {
          Set(State::Failed,e.what(),observer);
        } catch(...) {
          Set(State::Failed,"unknown worker exception",observer);
        }
      });
    } catch(const std::exception &e) {
      Set(State::Failed,e.what(),observer); return false;
    }
    return true;
  }
  void Cancel() { cancelled.store(true); }
  void Stop() { Cancel(); if(thread.joinable()) thread.join(); }
};
}
#endif
