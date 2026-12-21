#include "MainLoop.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>

namespace mantle {

namespace {

struct Task {
  const std::function<void()> *fn;
  bool done = false;
};

std::mutex mtx;
std::condition_variable cv;
std::deque<Task *> tasks;
bool woke = false;
bool stopping = false;

// lock held; runs one task without it
bool runOne(std::unique_lock<std::mutex> &lock) {
  if(tasks.empty()) return false;
  Task *task = tasks.front();
  tasks.pop_front();
  lock.unlock();
  (*task->fn)();
  lock.lock();
  task->done = true;
  cv.notify_all();
  return true;
}

}  // namespace

void MainLoop::wake() {
  {
    std::lock_guard<std::mutex> lock(mtx);
    if(woke) return;
    woke = true;
  }
  cv.notify_all();
}

bool MainLoop::runOnMain(const std::function<void()> &fn) {
  Task task{&fn};
  std::unique_lock<std::mutex> lock(mtx);
  if(stopping) return false;
  tasks.push_back(&task);
  cv.notify_all();
  cv.wait(lock, [&] { return task.done || stopping; });
  if(task.done) return true;
  for(auto it = tasks.begin(); it != tasks.end(); ++it)
    if(*it == &task) {  // stopping before the main thread got to it: take it back
      tasks.erase(it);
      return false;
    }
  cv.wait(lock, [&] { return task.done; });  // running right now
  return true;
}

void MainLoop::runFor(int ms) {
  auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  std::unique_lock<std::mutex> lock(mtx);
  while(true) {
    while(runOne(lock)) {}
    if(woke) break;
    if(!cv.wait_until(lock, until, [] { return woke || !tasks.empty(); })) break;
  }
  woke = false;
}

void MainLoop::runPending() {
  std::unique_lock<std::mutex> lock(mtx);
  while(runOne(lock)) {}
  woke = false;
}

bool MainLoop::woken() {
  std::lock_guard<std::mutex> lock(mtx);
  return woke;
}

void MainLoop::stop() {
  {
    std::lock_guard<std::mutex> lock(mtx);
    stopping = true;
  }
  cv.notify_all();
}

}  // namespace mantle
