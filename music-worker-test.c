// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-worker.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <stdexcept>

using mp3library::Worker;
static Worker::Snapshot Result(Worker::State state,const char *detail) {
  Worker::Snapshot result; result.state=state; result.detail=detail; return result;
}
int main() {
  Worker worker;
  assert(worker.Status().state==Worker::State::Idle);
  assert(!worker.Start({}));
  assert(worker.Start([](const std::atomic<bool> &cancel) {
    while(!cancel.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return Result(Worker::State::Cancelled,"stopped");
  }));
  assert(worker.Status().state==Worker::State::Running);
  assert(!worker.Start([](const std::atomic<bool>&){return Result(Worker::State::Complete,"");}));
  worker.Stop();
  assert(worker.Status().state==Worker::State::Cancelled && worker.Status().detail=="stopped");
  assert(worker.Start([](const std::atomic<bool>&){return Result(Worker::State::Complete,"done");}));
  worker.Stop();
  assert(worker.Status().state==Worker::State::Complete && worker.Status().detail=="done");
  assert(worker.Start([](const std::atomic<bool>&)->Worker::Snapshot {throw std::runtime_error("probe error");}));
  worker.Stop();
  assert(worker.Status().state==Worker::State::Failed && worker.Status().detail=="probe error");
  assert(worker.Start([](const std::atomic<bool>&){return Result(Worker::State::Idle,"");}));
  worker.Stop();
  assert(worker.Status().state==Worker::State::Failed);
  std::puts("music worker smoke test passed");
}
