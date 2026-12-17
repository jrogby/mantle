#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>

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
// "# title: ...", "# category: ..." and "# description: ..." used by the GUI.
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
    std::string title = name, description, category = "Other", line;
    std::ifstream in(presetPath(name));
    while(std::getline(in, line) && !line.empty() && line[0] == '#') {
      auto read = [&line](const std::string &key, std::string &value) {
        if(line.compare(0, key.size(), key) == 0) value = line.substr(key.size());
      };
      read("# title: ", title);
      read("# category: ", category);
      read("# description: ", description);
    }
    cJSON *preset = cJSON_CreateObject();
    cJSON_AddItemToArray(presets, preset);
    cJSON_AddStringToObject(preset, "name", name.c_str());
    cJSON_AddStringToObject(preset, "title", title.c_str());
    cJSON_AddStringToObject(preset, "description", description.c_str());
    cJSON_AddStringToObject(preset, "category", category.c_str());
  }
  r.json(root);
}

void presetLoad(Request &r) {
  std::string name = r.get("name");
  if(!presetNameValid(name)) return r.error("invalid preset name");
  std::string path = presetPath(name);
  if(path.empty()) return r.error("preset not found");
  r.pipeline.clear();
  if(!r.pipeline.parse(path)) return r.error("unable to parse preset");
  r.message("ok");
}

}  // namespace mantle
