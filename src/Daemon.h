
#pragma once

namespace mantle {

class Daemon {
 public:
  static void init();
  static bool detach(std::string pidfilename);
  static void cleanup();
};

}  // namespace mantle
