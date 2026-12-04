
#include <iostream>
#include <fstream>

#include "Daemon.h"
#include "Log.h"
#include "Factory.h"

#ifdef WIN32
#include <winsock2.h>
#include <windows.h>
#else
#include <unistd.h>  // for fork(), setsid(), etc. on POSIX systems
#endif

namespace mantle {

LOG_DECLARE("Daemon");

void Daemon::init() {
  Factory::init();

#ifdef WIN32
  // initialize network for Win32 platform
  {
    WSADATA wsaData;
    if(WSAStartup(MAKEWORD(2, 2), &wsaData) == -1) LOG(MANTLE_CRITICAL, "unable to initialize WinSock (v2.2)");
  }
#endif
}

bool Daemon::detach(std::string pidfilename) {
#ifndef WIN32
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
#endif
  // TODO implement other platform
  LOG(MANTLE_INFO, "This platform don't support detach yet.");
  return true;
}

void Daemon::cleanup() {
#ifdef _WIN32
  WSACleanup();
#endif

  Factory::cleanup();
  Log::cleanup();
}

}  // namespace mantle
