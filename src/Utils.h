
#pragma once

#include <string>
#include <vector>

namespace mantle {

#define PI 3.14159265

class Utils {
 public:
  static std::vector<std::string> tokenize(const std::string &str, const std::string &delimiters);
  static double time();
  static bool inList(const std::string &pattern, const std::string &str, const std::string &delimiters = ",");
  // s as one single-quoted shell word
  static std::string shellQuote(const std::string &s);
  static double degToRad(double deg);
  static double radToDeg(double rad);

  // Install layout. Read-only resources (gui, presets, data, media) live in
  // the resource root: $MANTLE_HOME, else <exe>/../share/mantle (installed),
  // else <exe>/.. (source tree, binary in build/).
  static const std::string &resourceRoot();
  static bool isInstalled();
  // Relative path that does not exist from the working directory: try the
  // user dir, then the resource root. Absolute paths and empty strings are returned unchanged.
  static std::string resolvePath(const std::string &path);
  // Writable data (save slots, own presets): $MANTLE_USER_DIR, else
  // ~/Library/Application Support/MANTLE when installed, else the source tree.
  static const std::string &userDir();
};

}  // namespace mantle
