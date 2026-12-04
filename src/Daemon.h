
#pragma once

namespace movid {

class Daemon {
 public:
  static void init();
  static bool detach(std::string pidfilename);
  static void cleanup();
};

}  // namespace movid
