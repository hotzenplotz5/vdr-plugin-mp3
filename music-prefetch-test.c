// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-prefetch.h"
#include <cassert>
#include <cstdio>

struct Resource { int value; bool prepared=false; explicit Resource(int n):value(n) {} };
int main() {
  std::mutex mutex;
  std::condition_variable changed;
  bool entered=false,released=false;
  mp3library::PrefetchWorker<Resource> worker([&](Resource &item){
    if(item.value==1) {
      std::unique_lock<std::mutex> lock(mutex);
      entered=true; changed.notify_all();
      changed.wait(lock,[&]{return released;});
    }
    if(item.value==3) return false;
    item.prepared=true; return true;
  });
  auto make=[](int v){return std::unique_ptr<Resource>(new Resource(v));};
  assert(worker.Submit(1,0,make(1)));
  {
    std::unique_lock<std::mutex> lock(mutex);
    assert(changed.wait_for(lock,std::chrono::seconds(5),[&]{return entered;}));
  }
  assert(!worker.Take(1,0)); // no waiting on a blocked prepare
  worker.Cancel();
  assert(worker.Submit(2,0,make(2)));
  {
    std::lock_guard<std::mutex> guard(mutex); released=true;
  }
  changed.notify_all();
  assert(worker.Wait(2,0,std::chrono::seconds(5)));
  assert(!worker.Take(1,0) && !worker.Take(2,1));
  auto result=worker.Take(2,0);
  assert(result && result->prepared && result->value==2);
  assert(!worker.Take(2,0));
  assert(worker.Submit(2,1,make(3)));
  assert(worker.Submit(3,1,make(4)));
  assert(worker.Wait(3,1,std::chrono::seconds(5)));
  worker.Cancel();
  assert(!worker.Take(3,1));
  worker.Stop();
  assert(!worker.Submit(3,1,make(5)));
  std::puts("music prefetch ownership, supersession and nonblocking take passed");
}
