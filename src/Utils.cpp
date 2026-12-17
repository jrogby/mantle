#include "Utils.h"

#include <sys/time.h>

#include <limits.h>
#include <mach-o/dyld.h>
#include <stdlib.h>
#include <sys/stat.h>

namespace mantle {

static bool path_exists(const std::string &p) {
  struct stat st{};
  return !p.empty() && stat(p.c_str(), &st) == 0;
}

static std::string exe_dir() {
  char buf[PATH_MAX];
  uint32_t size = sizeof(buf);
  if(_NSGetExecutablePath(buf, &size) != 0) return ".";
  char real[PATH_MAX];
  std::string p = realpath(buf, real) != nullptr ? real : buf;
  size_t slash = p.rfind('/');
  return slash == std::string::npos ? "." : p.substr(0, slash);
}

static bool g_installed = false;

const std::string &Utils::resourceRoot() {
  static const std::string root = [] {
    const char *env = getenv("MANTLE_HOME");
    if(env != nullptr && *env != '\0') return std::string(env);
    std::string dir = exe_dir();
    std::string share = dir + "/../share/mantle";
    if(path_exists(share + "/gui")) {
      g_installed = true;
      return share;
    }
    return dir + "/..";
  }();
  return root;
}

bool Utils::isInstalled() {
  resourceRoot();
  return g_installed;
}

std::string Utils::resolvePath(const std::string &path) {
  if(path.empty() || path[0] == '/' || path_exists(path)) return path;
  // user dir first: downloaded models and own media go there when installed
  for(const std::string &base : {userDir(), resourceRoot()}) {
    std::string alt = base + "/" + path;
    if(path_exists(alt)) return alt;
  }
  return path;
}

const std::string &Utils::userDir() {
  static const std::string dir = [] {
    const char *env = getenv("MANTLE_USER_DIR");
    if(env != nullptr && *env != '\0') return std::string(env);
    if(!isInstalled()) return resourceRoot();
    const char *home = getenv("HOME");
    return std::string(home != nullptr ? home : ".") + "/Library/Application Support/MANTLE";
  }();
  return dir;
}

std::vector<std::string> Utils::tokenize(const std::string &str, const std::string &delimiters) {
  std::string client = str;
  std::vector<std::string> result;

  while(!client.empty()) {
    std::string::size_type dPos = client.find_first_of(delimiters);
    if(dPos == 0) {
      client = client.substr(delimiters.length());
      result.push_back("");
    } else {
      std::string::size_type dPos = client.find_first_of(delimiters);
      std::string element = client.substr(0, dPos);
      result.push_back(element);

      if(dPos == std::string::npos)
        return result;
      else
        client = client.substr(dPos + delimiters.length());
    }
  }

  if(client.empty()) result.push_back("");

  return result;
}

double Utils::time() {
  struct timeval tv{};
  gettimeofday(&tv, nullptr);
  return ((double)tv.tv_sec) + ((double)tv.tv_usec) / 1000000.;
}

bool Utils::inList(const std::string &pattern, const std::string &str, const std::string &delimiters) {
  std::string::size_type lastPos = str.find_first_not_of(delimiters, 0);
  std::string::size_type pos = str.find_first_of(delimiters, lastPos);

  while(std::string::npos != pos || std::string::npos != lastPos) {
    if(str.substr(lastPos, pos - lastPos) == pattern) return true;
    lastPos = str.find_first_not_of(delimiters, pos);
    pos = str.find_first_of(delimiters, lastPos);
  }

  return false;
}

double Utils::radToDeg(double rad) { return rad * (180 / PI); }

std::string Utils::shellQuote(const std::string &s) {
  std::string out = "'";
  for(char c : s) {
    if(c == '\'')
      out += "'\\''";
    else
      out += c;
  }
  return out + "'";
}

double Utils::degToRad(double deg) { return deg * (PI / 180); }

}  // namespace mantle
