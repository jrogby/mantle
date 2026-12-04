
#include <time.h>
#include <stdlib.h>

#include "Log.h"
#include "pasync.h"

#ifndef WIN32
#include <syslog.h>
#endif

namespace mantle {

static pt::mutex(logmtx);

int g_loglevel = MANTLE_INFO;
bool g_use_syslog = false;

LogMessage::LogMessage(std::string name, std::string filename, int line, int level) {
  char buffer[64];
  time_t t = 0;
  struct tm *tmp = nullptr;

  if(!g_use_syslog) {
    t = time(nullptr);
    tmp = localtime(&t);
    strftime(buffer, sizeof(buffer), "%H:%M:%S", tmp);

    this->os << buffer << " | ";
  }
  this->os << Log::getLogLevelName(level) << " | ";
  this->os << (const char *)name.c_str() << " | ";
  this->level = level;
}

LogMessage::~LogMessage() {
  if(this->level <= g_loglevel) {
    logmtx.lock();
#ifndef WIN32
    if(g_use_syslog) {
      syslog(LOG_USER | Log::getSysLogLevel(this->level), "%s", this->os.str().c_str());
    } else {
      std::cout << this->os.str() << std::endl;
    }
#else
    std::cout << this->os.str() << std::endl;
#endif
    logmtx.unlock();
  }
}

void Log::init(bool use_syslog) {
#ifndef WIN32
  g_use_syslog = use_syslog;
#endif
  g_loglevel = MANTLE_INFO;
  if(getenv("MANTLE_DEBUG")) g_loglevel = MANTLE_DEBUG;
  if(getenv("MANTLE_TRACE")) g_loglevel = MANTLE_TRACE;
}

void Log::cleanup() {}

int Log::getSysLogLevel(int n) {
#ifndef WIN32
  switch(n) {
    case MANTLE_CRITICAL:
      return LOG_CRIT;
    case MANTLE_ERROR:
      return LOG_ERR;
    case MANTLE_WARNING:
      return LOG_WARNING;
    case MANTLE_INFO:
      return LOG_INFO;
    case MANTLE_DEBUG:
      return LOG_DEBUG;
    default:
      return 0;
  }
#endif
  // TODO implement for other platform
  return 0;
}

std::string Log::getLogLevelName(int n) {
  switch(n) {
    case MANTLE_CRITICAL:
      return "Critical";
    case MANTLE_ERROR:
      return "Error";
    case MANTLE_WARNING:
      return "Warning";
    case MANTLE_INFO:
      return "Info";
    case MANTLE_DEBUG:
      return "Debug";
    case MANTLE_TRACE:
      return "Trace";
  }
  return "Unknown";
}

}  // namespace mantle
