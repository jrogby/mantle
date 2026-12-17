#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include <sys/stat.h>

#include "../Pipeline.h"
#include "../Utils.h"
#include "Handlers.h"

namespace fs = std::filesystem;

namespace mantle {

static const int SLOT_MAX = 10;

// Save slots live in the user dir (source tree: presets/slots/)
static std::string slotDir() { return Utils::userDir() + "/presets/slots"; }

static std::string slotPath(int idx) { return slotDir() + "/slot-" + std::to_string(idx) + ".txt"; }

// ?idx=1..10; 0: an error was sent
static int slotIndex(Request &r) {
  if(!r.has("idx")) {
    r.error("missing idx");
    return 0;
  }
  long idx = r.getInt("idx");
  if(idx >= 1 && idx <= SLOT_MAX) return (int)idx;
  r.error("invalid idx");
  return 0;
}

void slotRefresh(Request &r) {
  cJSON *root = Request::ok();
  cJSON *slots = cJSON_AddArrayToObject(root, "slots");
  for(int i = 1; i <= SLOT_MAX; i++) {
    struct stat st{};
    cJSON *slot = cJSON_CreateObject();
    cJSON_AddItemToArray(slots, slot);
    cJSON_AddNumberToObject(slot, "lastmod", stat(slotPath(i).c_str(), &st) == 0 ? (double)st.st_mtime : 0);
  }
  r.json(root);
}

void slotLoad(Request &r) {
  int idx = slotIndex(r);
  if(idx == 0) return;
  r.pipeline.clear();
  if(!r.pipeline.parse(slotPath(idx))) return r.error("unable to parse slot");
  r.message("ok");
}

void slotSave(Request &r) {
  int idx = slotIndex(r);
  if(idx == 0) return;
  std::error_code ec;
  fs::create_directories(slotDir(), ec);
  std::ofstream out(slotPath(idx), std::ios::binary);
  if(!out) return r.error("unable to open slot for writing");
  out << r.pipeline.serializeCreation();
  out.close();
  if(!out) return r.error("unable to write slot");
  r.message("ok");
}

//
// Named presets: <resource root>/presets/*.txt plus <user dir>/presets/*.txt
// (a user preset with the same name wins). First lines may contain
// "# title: ...", "# category: ...", "# description: ..." and "# tags: a, b"
// used by the GUI. "# source: camera, video" marks a preset whose only source
// can be loaded as either of the two.
//
static std::vector<std::string> presetDirs() {
  std::vector<std::string> dirs = {Utils::userDir() + "/presets/"};
  std::string builtin = Utils::resourceRoot() + "/presets/";
  if(builtin != dirs[0]) dirs.push_back(builtin);
  return dirs;
}

// first directory holding <name>.txt, or "" if none
static std::string presetPath(const std::string &name) {
  std::error_code ec;
  for(const std::string &dir : presetDirs()) {
    std::string path = dir + name + ".txt";
    if(fs::exists(path, ec)) return path;
  }
  return "";
}

static bool presetNameValid(const std::string &name) {
  return !name.empty() && name.size() <= 64 &&
         std::all_of(name.begin(), name.end(), [](unsigned char c) { return isalnum(c) || c == '-' || c == '_'; });
}

struct PresetHeader {
  std::string title, description, category = "Other";
  std::vector<std::string> tags, sources;
};

// "a, b" → {"a", "b"}
static std::vector<std::string> splitList(const std::string &text) {
  std::vector<std::string> items;
  std::istringstream in(text);
  std::string item;
  while(std::getline(in, item, ',')) {
    size_t a = item.find_first_not_of(" \t\r"), b = item.find_last_not_of(" \t\r");
    if(a != std::string::npos) items.push_back(item.substr(a, b - a + 1));
  }
  return items;
}

static PresetHeader readHeader(std::istream &in) {
  PresetHeader h;
  std::string line, tags, sources;
  while(std::getline(in, line) && !line.empty() && line[0] == '#') {
    auto read = [&line](const std::string &key, std::string &value) {
      if(line.compare(0, key.size(), key) == 0) value = line.substr(key.size());
    };
    read("# title: ", h.title);
    read("# category: ", h.category);
    read("# description: ", h.description);
    read("# tags: ", tags);
    read("# source: ", sources);
  }
  h.tags = splitList(tags);
  h.sources = splitList(sources);
  return h;
}

// the sample clip a preset plays when its camera is replaced by a video
static const char *const SAMPLE_VIDEO = "media/target-1080p.mp4";

// The pipeline text with its source module turned into a Camera or a Video.
// Settings both have are kept; those of the replaced module are dropped.
static std::string withSource(const std::string &text, const std::string &source) {
  const std::string wanted = source == "camera" ? "Camera" : "Video";
  std::istringstream in(text);
  std::ostringstream out;
  std::set<std::string> replaced;
  std::string line;
  while(std::getline(in, line)) {
    std::istringstream words(line);
    std::string command, a, b;
    words >> command >> a >> b;
    if(command == "create" && (a == "Camera" || a == "Video") && a != wanted) {
      replaced.insert(b);
      out << "create " << wanted << " " << b << "\n";
      if(wanted == "Video") out << "set " << b << " filename " << SAMPLE_VIDEO << "\nset " << b << " loop 1\n";
      continue;
    }
    if(command == "set" && replaced.count(a) != 0 && b != "scale" && b != "use_thread") continue;
    out << line << "\n";
  }
  return out.str();
}

static void addStrings(cJSON *parent, const char *key, const std::vector<std::string> &items) {
  cJSON *array = cJSON_AddArrayToObject(parent, key);
  for(const std::string &item : items) cJSON_AddItemToArray(array, cJSON_CreateString(item.c_str()));
}

void presetList(Request &r) {
  std::set<std::string> names;
  for(const std::string &dir : presetDirs()) {
    std::error_code ec;
    for(fs::directory_iterator it(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
      const fs::path &file = it->path();
      if(file.extension() == ".txt" && presetNameValid(file.stem().string())) names.insert(file.stem().string());
    }
  }

  cJSON *root = Request::ok();
  cJSON *presets = cJSON_AddArrayToObject(root, "presets");
  for(const std::string &name : names) {
    std::ifstream in(presetPath(name));
    PresetHeader h = readHeader(in);
    cJSON *preset = cJSON_CreateObject();
    cJSON_AddItemToArray(presets, preset);
    cJSON_AddStringToObject(preset, "name", name.c_str());
    cJSON_AddStringToObject(preset, "title", h.title.empty() ? name.c_str() : h.title.c_str());
    cJSON_AddStringToObject(preset, "description", h.description.c_str());
    cJSON_AddStringToObject(preset, "category", h.category.c_str());
    addStrings(preset, "tags", h.tags);
    addStrings(preset, "sources", h.sources);
  }
  r.json(root);
}

// ?name=<preset>[&source=camera|video]
void presetLoad(Request &r) {
  std::string name = r.get("name");
  if(!presetNameValid(name)) return r.error("invalid preset name");
  std::string path = presetPath(name);
  if(path.empty()) return r.error("preset not found");
  std::ifstream in(path);
  std::stringstream content;
  content << in.rdbuf();
  if(!in) return r.error("unable to read preset");
  std::string text = content.str();
  if(r.has("source")) {
    const std::string source = r.get("source");
    const std::vector<std::string> sources = readHeader(content).sources;
    if((source != "camera" && source != "video") || std::find(sources.begin(), sources.end(), source) == sources.end())
      return r.error("preset has no source " + source);
    text = withSource(text, source);
  }
  r.pipeline.clear();
  if(!r.pipeline.parseText(text)) return r.error("unable to parse preset");
  r.message("ok");
}

}  // namespace mantle
