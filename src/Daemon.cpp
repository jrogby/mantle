
#include <iostream>
#include <fstream>

#include "Daemon.h"
#include "Log.h"
#include "Factory.h"

#include <unistd.h>  // for fork(), setsid(), etc. on POSIX systems

namespace mantle {

LOG_DECLARE("Daemon");

void Daemon::init() { Factory::init(); }

bool Daemon::detach(std::string pidfilename) {
  pid_t pid = fork();
  if(pid > 0) {
    LOG(MANTLE_INFO, "child process created with pid " << pid);
    try {
      std::ofstream pidfile(pidfilename.c_str(), std::ios::out | std::ios::trunc);
      if(pidfile) {
        pidfile << pid << std::endl;
        pidfile.close();
      } else {
        LOG(MANTLE_ERROR, "Cannot write pidfile " << pidfilename);
      }
    } catch(std::exception x) { LOG(MANTLE_ERROR, "Cannot write pidfile " << pidfilename << ": " << x.what()); }
  }
  if(pid < 0) LOG(MANTLE_ERROR, "no child process could be created, but this process is still living");
  return (pid <= 0);
}

void Daemon::cleanup() {
  Factory::cleanup();
  Log::cleanup();
}

}  // namespace mantle
