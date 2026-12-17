/*
 * Unit tests that need no daemon, window, camera, model or media file.
 * Usage: build/mantle-tests [name filter]
 */

#include <cstring>
#include "Factory.h"
#include "Log.h"
#include "test.h"

namespace mantle {
int g_config_delay = 5;  // defined by the daemon (mantle.cpp), used by Pipeline
}

int main(int argc, char **argv) {
  using namespace mantle;
  const char *filter = argc > 1 ? argv[1] : "";
  g_loglevel = MANTLE_ERROR;
  Factory::init();
  int passed = 0, failed = 0, skipped = 0;
  for(const test::Case &c : test::cases()) {
    if(strstr(c.name, filter) == nullptr) continue;
    int before = test::failures();
    std::string skip;
    try {
      c.fn();
    } catch(const test::Skip &s) { skip = s.reason; } catch(const std::exception &e) {
      test::fail(c.name, 0, std::string("exception: ") + e.what());
    }
    bool ok = test::failures() == before;
    if(!ok)
      failed++;
    else if(!skip.empty())
      skipped++;
    else
      passed++;
    std::cout << (!ok ? "FAIL " : !skip.empty() ? "SKIP " : "PASS ") << c.name << (skip.empty() ? "" : " - " + skip) << std::endl;
  }
  std::cout << passed << " passed, " << failed << " failed, " << skipped << " skipped" << std::endl;
  return failed > 0 || passed + skipped == 0 ? 1 : 0;
}
