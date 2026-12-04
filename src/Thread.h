
#pragma once

#include "pasync.h"

namespace mantle {

class Thread;

typedef void (*thread_process_t)(Thread *thread);

class Thread : public pt::thread {
 public:
  Thread(thread_process_t _process, void *_userdata);
  virtual ~Thread();
  void *getUserData();
  void execute();
  void stop();
  bool wantQuit();
  bool relax(int);

 private:
  thread_process_t process;
  void *userdata;
  bool want_quit;
};

}  // namespace mantle
