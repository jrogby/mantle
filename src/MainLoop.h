#pragma once

#include <functional>

namespace mantle {

/*
 * The main thread's loop (mantle.cpp): waits until there is something to do,
 * instead of sleeping a fixed time between pipeline passes.
 *
 * Woken by:
 *   - wake(): a module without its own thread got new input (Module::notifyUpdate),
 *     so the next pipeline pass runs at once (frames flow at the speed of the
 *     modules, not one per sleep);
 *   - runOnMain(): another thread (the web server) needs something done on the
 *     main thread, where the pipeline and the windows live.
 * Sources (Video, Camera) are still polled at least every 'delay' ms.
 */
class MainLoop {
 public:
  // any thread: pipeline work is waiting
  static void wake();
  // another thread: run fn on the main thread and wait for it; false when the
  // loop is stopping (fn did not run)
  static bool runOnMain(const std::function<void()> &fn);

  // main thread: run waiting tasks; return when woken or after ms
  static void runFor(int ms);
  // main thread: run waiting tasks, don't wait
  static void runPending();
  // main thread: a wake() is pending (the next pass should not wait)
  static bool woken();
  // main thread: refuse new tasks, give back waiting ones (shutdown)
  static void stop();
};

}  // namespace mantle
