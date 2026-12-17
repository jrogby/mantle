#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <event2/buffer.h>
#include <event2/http.h>

#include "../Log.h"
#include "../Utils.h"
#include "Handlers.h"

//
// File picking for the GUI. A browser never sees real paths of dropped or
// picked files, so the GUI either browses the server's filesystem (/fs/list,
// returns real paths, nothing copied). A dropped file is located on disk by
// name + size (/fs/locate) and used in place; only if it cannot be found is it
// uploaded (/fs/upload) to a cache outside the project.
//

namespace fs = std::filesystem;

namespace mantle {

LOG_DECLARE("Server");

// "mp4" for "clip.MP4"
static std::string lowerExt(const std::string &name) {
  std::string ext = fs::path(name).extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)tolower(c); });
  return ext.empty() ? ext : ext.substr(1);
}

// video, image, model or "" for a file the pipeline cannot use
static std::string kindOf(const std::string &ext) {
  static const std::vector<std::pair<const char *, std::vector<std::string>>> kinds = {
      {"video", {"mp4", "mov", "m4v", "avi", "mkv", "webm", "mpg", "mpeg"}},
      {"image", {"jpg", "jpeg", "png", "bmp", "webp", "tif", "tiff"}},
      {"model", {"onnx", "xml", "caffemodel", "prototxt", "pb", "tflite", "dat", "yml", "yaml"}}};
  for(const auto &kind : kinds)
    if(std::find(kind.second.begin(), kind.second.end(), ext) != kind.second.end()) return kind.first;
  return "";
}

static std::string workingDir() {
  std::error_code ec;
  std::string cwd = fs::current_path(ec).string();
  return ec ? "." : cwd;
}

// path relative to the working directory when inside it (presets use those)
static std::string displayPath(const std::string &abs) {
  std::string cwd = workingDir() + "/";
  return abs.compare(0, cwd.size(), cwd) == 0 ? abs.substr(cwd.size()) : abs;
}

static std::string homeDir() {
  const char *home = getenv("HOME");
  return home ? home : "";
}

static bool isFileOfSize(const std::string &path, long long size) {
  struct stat st{};
  return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size == size;
}

// ?path=DIR (or a file in it) &kind=video|image|model|media (both first), default all
void filesList(Request &r) {
  std::string path = r.get("path", "."), kind = r.get("kind");
  if(path.empty()) path = ".";
  if(path[0] == '~') path = homeDir() + path.substr(1);

  char resolved[PATH_MAX];
  if(realpath(path.c_str(), resolved) == nullptr) return r.error("path not found");
  std::error_code ec;
  fs::path dir = resolved;
  if(!fs::is_directory(dir, ec)) dir = dir.parent_path();
  fs::directory_iterator it(dir, ec);
  if(ec) return r.error("unable to open directory");

  struct Entry {
    std::string name;
    bool isdir;
    long long size;
  };
  std::vector<Entry> entries;
  for(; !ec && it != fs::directory_iterator(); it.increment(ec)) {
    std::string full = it->path().string(), name = it->path().filename().string();
    if(name[0] == '.') continue;
    struct stat st{};
    if(stat(full.c_str(), &st) != 0) continue;
    bool isdir = S_ISDIR(st.st_mode);
    if(!isdir) {
      std::string k = kindOf(lowerExt(name));
      if(k.empty()) continue;
      if(!kind.empty() && kind != k && !(kind == "media" && k != "model")) continue;
    }
    entries.push_back({name, isdir, (long long)st.st_size});
  }
  std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
    if(a.isdir != b.isdir) return a.isdir;
    return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
  });

  cJSON *root = Request::ok();
  cJSON_AddStringToObject(root, "path", dir.c_str());
  cJSON_AddStringToObject(root, "display", displayPath(dir.string()).c_str());
  cJSON_AddStringToObject(root, "cwd", workingDir().c_str());
  if(dir != "/") cJSON_AddStringToObject(root, "parent", dir.parent_path().c_str());
  cJSON *list = cJSON_AddArrayToObject(root, "entries");
  for(const Entry &e : entries) {
    cJSON *item = cJSON_CreateObject();
    cJSON_AddItemToArray(list, item);
    cJSON_AddStringToObject(item, "name", e.name.c_str());
    cJSON_AddStringToObject(item, "path", displayPath((dir / e.name).string()).c_str());
    cJSON_AddNumberToObject(item, "dir", e.isdir ? 1 : 0);
    cJSON_AddNumberToObject(item, "size", (double)e.size);
  }
  r.json(root);
}

// Find a dropped file on disk by name + size, so it can be used in place.
// Looks in the usual folders first, then asks Spotlight.
void filesLocate(Request &r) {
  std::string name = r.get("name");
  long long size = r.getInt("size");
  if(name.empty() || name.find('/') != std::string::npos || size <= 0) return r.error("invalid name or size");

  std::vector<std::string> dirs = {"media", "data/models", "data/haarcascades"};
  std::string home = homeDir();
  if(!home.empty())
    for(const char *d : {"Downloads", "Desktop", "Movies", "Pictures", "Documents"}) dirs.push_back(home + "/" + d);
  std::vector<std::string> hits;
  for(const std::string &dir : dirs)
    if(isFileOfSize(dir + "/" + name, size)) hits.push_back(dir + "/" + name);

  if(hits.empty()) {
    std::string cmd = "/usr/bin/mdfind -name " + Utils::shellQuote(name) + " 2>/dev/null";
    FILE *fp = popen(cmd.c_str(), "r");
    if(fp != nullptr) {
      char line[PATH_MAX + 2];
      while(fgets(line, sizeof(line), fp) != nullptr) {
        std::string path = line;
        while(!path.empty() && (path.back() == '\n' || path.back() == '\r')) path.pop_back();
        if(fs::path(path).filename() == name && isFileOfSize(path, size)) hits.push_back(path);
      }
      pclose(fp);
    }
  }

  cJSON *root = Request::ok(hits.empty() ? "not found" : "ok");
  if(hits.size() == 1) cJSON_AddStringToObject(root, "path", displayPath(hits[0]).c_str());
  cJSON *matches = cJSON_AddArrayToObject(root, "matches");
  for(size_t i = 0; i < hits.size() && i < 20; i++) cJSON_AddItemToArray(matches, cJSON_CreateString(displayPath(hits[i]).c_str()));
  r.json(root);
}

// keeps only a safe base name
static std::string safeName(std::string name) {
  size_t slash = name.find_last_of("/\\");
  if(slash != std::string::npos) name = name.substr(slash + 1);
  for(char &c : name)
    if(!(isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_')) c = '_';
  name.erase(0, std::min(name.find_first_not_of('.'), name.size()));
  return name;
}

static void sendPath(Request &r, const char *message, const std::string &path) {
  cJSON *root = Request::ok(message);
  cJSON_AddStringToObject(root, "path", path.c_str());
  r.json(root);
}

// POST ?name=FILE with the file as body
void filesUpload(Request &r) {
  if(evhttp_request_get_command(r.raw) != EVHTTP_REQ_POST) return r.error("POST required");
  // custom header: a cross-site page cannot send it without a CORS preflight,
  // which this server never grants
  if(evhttp_find_header(evhttp_request_get_input_headers(r.raw), "X-MANTLE-Upload") == nullptr) return r.error("missing upload header");

  std::string name = safeName(r.get("name"));
  std::string ext = lowerExt(name);
  if(kindOf(ext).empty()) return r.error("unsupported file type");

  evbuffer *body = evhttp_request_get_input_buffer(r.raw);
  size_t len = evbuffer_get_length(body);
  if(len == 0) return r.error("empty upload");

  // last resort for drops that could not be located: a cache outside the
  // project, so media/ and data/ only hold files the user put there
  std::string home = homeDir();
  std::string dir = home.empty() ? "/tmp/mantle-uploads" : home + "/Library/Caches/mantle/uploads";
  std::error_code ec;
  fs::create_directories(dir, ec);

  // never overwrite: same name and size = same file, reuse it; else add a suffix
  std::string stem = name.substr(0, name.size() - ext.size() - 1);
  std::string path = dir + "/" + name;
  for(int n = 1; fs::exists(path, ec); n++) {
    if(isFileOfSize(path, (long long)len)) return sendPath(r, "already present", path);
    path = dir + "/" + stem + "-" + std::to_string(n) + "." + ext;
  }

  FILE *fd = fopen(path.c_str(), "wb");
  if(fd == nullptr) return r.error("unable to write file");
  bool ok = true;
  while(ok && evbuffer_get_length(body) > 0) {
    evbuffer_iovec v{};
    if(evbuffer_peek(body, -1, nullptr, &v, 1) < 1) break;
    ok = fwrite(v.iov_base, 1, v.iov_len, fd) == v.iov_len;
    evbuffer_drain(body, v.iov_len);
  }
  if(fclose(fd) != 0 || !ok) {
    unlink(path.c_str());
    return r.error("write failed");
  }
  LOG(MANTLE_INFO, "web: uploaded " << path << " (" << len << " bytes)");
  sendPath(r, "ok", path);
}

}  // namespace mantle
