
#pragma once

#include <sstream>
#include <iostream>
#include <string>

namespace mantle {

#ifdef NO_LOG

#define LOG_DECLARE(x)
#define LOG(level, x)
#define LOGX(level, x)
#define LOGM(level, x)

#else  // NO_LOG

#define LOG_DECLARE(x) static char log_name[] = x;

#define LOG(level, x)                                                             \
  do {                                                                            \
    if(level <= g_loglevel) LogMessage(log_name, __FILE__, __LINE__, level) << x; \
  } while(0);

#define LOGX(level, x)                                                                   \
  do {                                                                                   \
    if(level <= g_loglevel) LogMessage(this->getName(), __FILE__, __LINE__, level) << x; \
  } while(0);

#define LOGM(level, x)                                                                                                              \
  do {                                                                                                                              \
    if(level <= g_loglevel) LogMessage(log_name, __FILE__, __LINE__, level) << "<" << this->property("id").asString() << "> " << x; \
  } while(0);

#endif  // NO_LOG

#define _LOG_FUNC                                  \
  {                                                \
    if(this->level <= g_loglevel) this->os << __n; \
    return *this;                                  \
  }

extern int g_loglevel;

enum {
  MANTLE_CRITICAL = 0,
  MANTLE_ERROR = 1,
  MANTLE_WARNING = 2,
  MANTLE_INFO = 3,
  MANTLE_DEBUG = 4,
  MANTLE_TRACE = 5,
};

class Log {
 public:
  static void init(bool use_syslog);
  static void cleanup();
  static int getSysLogLevel(int n);
  static std::string getLogLevelName(int n);
};

class LogMessage {
 public:
  LogMessage(std::string name, std::string filename, int line, int level);
  ~LogMessage();

  LogMessage &operator<<(bool __n) _LOG_FUNC;
  LogMessage &operator<<(char __n) _LOG_FUNC;
  LogMessage &operator<<(short __n) _LOG_FUNC;
  LogMessage &operator<<(int __n) _LOG_FUNC;
  LogMessage &operator<<(long __n) _LOG_FUNC;
  LogMessage &operator<<(unsigned char __n) _LOG_FUNC;
  LogMessage &operator<<(unsigned short __n) _LOG_FUNC;
  LogMessage &operator<<(unsigned int __n) _LOG_FUNC;
  LogMessage &operator<<(unsigned long __n) _LOG_FUNC;
  LogMessage &operator<<(float __n) _LOG_FUNC;
  LogMessage &operator<<(double __n) _LOG_FUNC;
  LogMessage &operator<<(std::string __n) _LOG_FUNC;
  LogMessage &operator<<(const char *__n) _LOG_FUNC;

 private:
  std::ostringstream os;
  int level;
};

}  // namespace mantle
