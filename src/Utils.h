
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
  static double degToRad(double deg);
  static double radToDeg(double rad);
};

}  // namespace mantle
