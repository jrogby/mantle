/* Property values, module settings (show_if, choices, reset), presets and per-model memory. */

#include <algorithm>
#include <memory>
#include <set>
#include "Factory.h"
#include "Module.h"
#include "Property.h"
#include "test.h"

using namespace mantle;

namespace {

typedef std::unique_ptr<Module> ModulePtr;

ModulePtr create(const std::string &name) { return ModulePtr(Factory::getInstance()->create(name)); }

std::vector<std::string> split(const std::string &s, char sep) {
  std::vector<std::string> out;
  std::istringstream ss(s);
  std::string item;
  while(std::getline(ss, item, sep)) out.push_back(item);
  return out;
}

bool contains(const std::vector<std::string> &v, const std::string &s) { return std::find(v.begin(), v.end(), s) != v.end(); }

}  // namespace

TEST(property_converts_to_its_type) {
  Property i(3), d(0.5), b(false), s("x");
  i.set(std::string("42"));
  d.set(std::string("1.25"));
  b.set(std::string("true"));
  s.set(7);
  CHECK_EQ(i.asInteger(), 42);
  CHECK_EQ(d.asDouble(), 1.25);
  CHECK_EQ(b.asBool(), true);
  CHECK_EQ(s.asString(), std::string("7"));
  b.set(std::string("1"));
  CHECK_EQ(b.asString(), std::string("true"));
  b.set(std::string("off"));
  CHECK_EQ(b.asBool(), false);
  Property p((PointList()));
  p.set(std::string("1,2;3.5,4;bad;"));
  CHECK_EQ(p.asPointList().size(), (size_t)2);
  CHECK_EQ(p.asString(), std::string("1,2;3.5,4;"));
}

TEST(property_limits_keep_fractions) {
  Property p(1.0);
  p.setMin(0.2);
  p.setMax(5);
  CHECK_EQ(p.getMin(), 0.2);
  CHECK_EQ(p.getMax(), 5.0);
}

TEST(property_readonly_and_callbacks) {
  Property p("a");
  int calls = 0;
  p.addCallback([](Property *, void *n) { (*static_cast<int *>(n))++; }, &calls);
  p.set("b");
  CHECK_EQ(calls, 1);
  p.setReadOnly(true);
  p.set("c");
  CHECK_EQ(p.asString(), std::string("b"));
  CHECK_EQ(calls, 1);
  p.setInfo("d");  // the module itself may still write it
  CHECK_EQ(p.asString(), std::string("d"));
  CHECK(p.isReadOnly());
}

TEST(module_settings_are_consistent) {
  for(const std::string &name : Factory::getInstance()->list()) {
    ModulePtr m = create(name);
    CHECK_MSG(m != nullptr, name);
    if(!m) continue;
    std::map<std::string, Property *> &props = m->getProperties();
    for(auto &kv : props) {
      Property *p = kv.second;
      std::string where = name + "." + kv.first;
      if(p->haveChoices())
        CHECK_MSG(contains(split(p->getChoices(), ';'), p->asString()), where << ": default '" << p->asString() << "' is not a choice");
      if(p->haveMin() && p->haveMax()) CHECK_MSG(p->getMin() < p->getMax(), where);
      if(p->haveMin()) CHECK_MSG(p->asDouble() >= p->getMin(), where << ": default below min");
      if(p->haveMax()) CHECK_MSG(p->asDouble() <= p->getMax(), where << ": default above max");

      const std::string &cond = p->getShowIf();
      if(cond.empty()) continue;
      size_t op = cond.find_first_of("!=~");
      CHECK_MSG(op != std::string::npos && op > 0, where << ": malformed show_if '" << cond << "'");
      if(op == std::string::npos) continue;
      std::string key = cond.substr(0, op), values = cond.substr(op + (cond[op] == '!' ? 2 : 1));
      CHECK_MSG(key != kv.first, where << ": show_if depends on itself");
      CHECK_MSG(props.count(key), where << ": show_if names unknown setting '" << key << "'");
      if(!props.count(key) || !props[key]->haveChoices()) continue;
      for(const std::string &v : split(values, '|')) {
        bool ok = false;
        for(const std::string &c : split(props[key]->getChoices(), ';'))
          ok = ok || (cond[op] == '~' ? c.find(v) != std::string::npos : c == v);
        CHECK_MSG(ok, where << ": show_if '" << cond << "': '" << v << "' is not a choice of " << key);
      }
    }
  }
}

TEST(module_reset_restores_defaults) {
  for(const std::string &name : Factory::getInstance()->list()) {
    ModulePtr m = create(name);
    if(!m) continue;
    std::map<std::string, std::string> defaults;
    for(auto &kv : m->getProperties()) {
      std::string d;
      if(m->propertyDefault(kv.first, d)) defaults[kv.first] = d;
    }
    for(auto &kv : defaults) {
      Property &p = m->property(kv.first);
      if(p.getType() == MANTLE_PROPERTY_BOOL)
        p.set(!p.asBool());
      else if(p.haveChoices())
        p.set(split(p.getChoices(), ';').back());
      else if(p.getType() == MANTLE_PROPERTY_INTEGER || p.getType() == MANTLE_PROPERTY_DOUBLE)
        p.set(p.asDouble() + 1);
    }
    m->resetAll();
    for(auto &kv : defaults)
      CHECK_MSG(m->property(kv.first).asString() == kv.second,
                name << "." << kv.first << ": '" << m->property(kv.first).asString() << "' instead of '" << kv.second << "'");
  }
}

TEST(vr_lens_edit_switches_to_manual) {
  ModulePtr m = create("VRFaceUnwarp");
  m->property("fov").set(200.0);
  CHECK_EQ(m->property("lens").asString(), std::string("manual"));
  m->property("lens").set("auto");
  CHECK_MSG(m->property("detect_again").asBool(), "back to auto must replace the edited values");
}

TEST(tonemap_preset_becomes_custom) {
  ModulePtr m = create("ToneMap");
  m->property("preset").set("punchy");
  CHECK_EQ(m->property("operator").asString(), std::string("agx"));
  CHECK_EQ(m->property("contrast").asDouble(), 1.35);
  // writing the same value again (a pipeline file does) keeps the preset
  m->property("contrast").set(1.35);
  CHECK_EQ(m->property("preset").asString(), std::string("punchy"));
  m->property("contrast").set(1.2);
  CHECK_EQ(m->property("preset").asString(), std::string("custom"));
  CHECK_EQ(m->property("operator").asString(), std::string("agx"));
  // back to a preset: all its values apply again
  m->property("preset").set("natural");
  CHECK_EQ(m->property("operator").asString(), std::string("bt2390"));
  CHECK_EQ(m->property("contrast").asDouble(), 1.0);
  // settings outside the look do not affect the preset
  m->property("sdr_white").set(100.0);
  CHECK_EQ(m->property("preset").asString(), std::string("natural"));
}

TEST(gpu_transform_preset_becomes_custom) {
  ModulePtr m = create("GpuTransform");
  m->property("height").set(720);
  m->property("preset").set("right_half");
  CHECK_EQ(m->property("crop_x").asDouble(), 0.5);
  CHECK_EQ(m->property("crop_w").asDouble(), 0.5);
  m->property("preset").set("rotate_right");
  CHECK_EQ(m->property("crop_w").asDouble(), 1.0);
  CHECK_EQ(m->property("rotate").asString(), std::string("90"));
  CHECK_EQ(m->property("height").asInteger(), 720);  // the size is not part of a preset
  CHECK_EQ(m->property("preset").asString(), std::string("rotate_right"));
  m->property("flip").set("horizontal");
  CHECK_EQ(m->property("preset").asString(), std::string("custom"));
  CHECK_EQ(m->property("rotate").asString(), std::string("90"));
}

TEST(face_edit_preset_becomes_custom) {
  ModulePtr m = create("FaceEdit");
  CHECK_EQ(m->property("preset").asString(), std::string("smile"));
  m->property("preset").set("surprised");
  CHECK_EQ(m->property("smile").asDouble(), 0.0);
  CHECK_EQ(m->property("eye_open").asDouble(), 1.0);
  m->property("smile").set(0.5);
  CHECK_EQ(m->property("preset").asString(), std::string("custom"));
  CHECK_EQ(m->property("eye_open").asDouble(), 1.0);
}

TEST(model_preset_sets_model_input) {
  ModulePtr m = create("FaceRestore");
  m->property("preset").set("gpen_256");
  CHECK_EQ(m->property("input_size").asInteger(), 256);
  CHECK_EQ(m->property("template").asString(), std::string("arcface_128"));
  CHECK(m->property("model").asString().find("gpen256") != std::string::npos);
  m->property("preset").set("codeformer");
  CHECK_EQ(m->property("input_size").asInteger(), 512);
  CHECK_EQ(m->property("fidelity_input").asString(), std::string("weight"));
  // custom keeps what is there as the starting point
  m->property("preset").set("custom");
  CHECK_EQ(m->property("input_size").asInteger(), 512);
  CHECK(m->property("model").asString().find("codeformer") != std::string::npos);
}

TEST(model_settings_remembered_per_model) {
  ModulePtr m = create("FaceRestore");
  m->property("preset").set("gpen_256");
  m->property("blend").set(0.4);
  m->property("preset").set("gfpgan_1.4");
  m->property("blend").set(0.9);
  m->property("preset").set("gpen_256");
  CHECK_EQ(m->property("blend").asDouble(), 0.4);
  m->property("preset").set("gfpgan_1.4");
  CHECK_EQ(m->property("blend").asDouble(), 0.9);

  // saved with the pipeline: another module gets the memory from the JSON
  ModulePtr other = create("FaceRestore");
  Module::loading = true;
  other->property("model_settings").set(m->property("model_settings").asString());
  Module::loading = false;
  other->property("preset").set("gpen_256");
  CHECK_EQ(other->property("blend").asDouble(), 0.4);

  m->resetAll();
  m->property("preset").set("gpen_256");
  CHECK_EQ(m->property("blend").asDouble(), 1.0);
}
