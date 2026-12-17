#pragma once

/*
 * Minimal unit test harness. TEST(name) { ... } registers a test; CHECK* record
 * a failure and carry on; SKIP(reason) ends the test without failing it.
 */

#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace mantle {
namespace test {

struct Skip {
  std::string reason;
};

struct Case {
  const char *name;
  void (*fn)();
};

inline std::vector<Case> &cases() {
  static std::vector<Case> c;
  return c;
}
inline int &failures() {
  static int n = 0;
  return n;
}
struct Register {
  Register(const char *name, void (*fn)()) { cases().push_back({name, fn}); }
};

inline void fail(const char *file, int line, const std::string &msg) {
  failures()++;
  std::cout << "    " << file << ":" << line << ": " << msg << std::endl;
}

}  // namespace test
}  // namespace mantle

#define TEST(name)                                                   \
  static void test_##name();                                         \
  static mantle::test::Register register_##name(#name, test_##name); \
  static void test_##name()

#define SKIP(reason) \
  throw mantle::test::Skip { reason }

// optional extra arguments are streamed into the failure message
#define CHECK_MSG(cond, msg)                             \
  do {                                                   \
    if(!(cond)) {                                        \
      std::ostringstream _os;                            \
      _os << "CHECK(" << #cond << ") " << msg;           \
      mantle::test::fail(__FILE__, __LINE__, _os.str()); \
    }                                                    \
  } while(0)
#define CHECK(cond) CHECK_MSG(cond, "")

#define CHECK_EQ(a, b)                                                    \
  do {                                                                    \
    auto _a = (a);                                                        \
    auto _b = (b);                                                        \
    if(!(_a == _b)) {                                                     \
      std::ostringstream _os;                                             \
      _os << #a << " == " << #b << ": got " << _a << ", expected " << _b; \
      mantle::test::fail(__FILE__, __LINE__, _os.str());                  \
    }                                                                     \
  } while(0)

#define CHECK_NEAR(a, b, tol, msg)                                                                       \
  do {                                                                                                   \
    double _a = (a), _b = (b);                                                                           \
    if(!(std::fabs(_a - _b) <= (tol))) {                                                                 \
      std::ostringstream _os;                                                                            \
      _os << #a << " ~ " << #b << ": got " << _a << ", expected " << _b << " +-" << (tol) << " " << msg; \
      mantle::test::fail(__FILE__, __LINE__, _os.str());                                                 \
    }                                                                                                    \
  } while(0)
