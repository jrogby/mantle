#pragma once

/*
 * ModelSettings: settings that belong to the loaded model rather than to the
 * module, shared by the face modules.
 *
 * Profile: data/models/<model file>.json (optional), e.g.
 *   { "title": "GFPGAN v1.4",
 *     "model":    { "input_size": 512, "normalize": "-1..1", "color_order": "rgb" },
 *     "defaults": { "blend": 1.0, "feather": 0.08, "interval": 10 } }
 * "model" holds facts about the file: applied whenever that model is chosen.
 * "defaults" holds tuning starting points: applied when a preset is picked
 * and there is nothing remembered for the model. Keys are property names.
 *
 * Memory: when the model changes, the values of the 'tuned' properties are
 * remembered for the old model and the new model's remembered values come
 * back. Kept as JSON in the hidden property 'model_settings', so they are
 * saved with the pipeline.
 */

#include <map>
#include <string>
#include <vector>

namespace mantle {

class Module;

class ModelSettings {
 public:
  // creates the hidden 'model_settings' property: call before creating the
  // module's other properties, so a saved pipeline restores it first
  ModelSettings(Module *module, std::vector<std::string> tuned);

  // after the module's properties exist: watch its 'model' property
  void attach();

  // a preset was picked (not while a pipeline file loads): apply the model's
  // profile defaults unless values are remembered for it
  void presetPicked();

  // the model's profile title, "" without profile
  std::string title();

  // value the loaded model's profile gives a property ("model" or "defaults"),
  // formatted like the property's own asString(); false if it has none
  bool profileValue(const std::string &name, std::string &out);

  // drop everything remembered per model
  void forget();

  // a value is remembered for the current model
  bool remembered(const std::string &name);

 private:
  void switchTo(const std::string &model);
  void applyProfile(const std::string &model, bool facts, bool defaults);
  void loadMemory();
  void saveMemory();
  static std::string key(const std::string &model);  // file name

  Module *module;
  std::vector<std::string> tuned;
  std::string current;  // model the module's tuned values belong to
  std::map<std::string, std::map<std::string, std::string> > memory;
  bool applying = false;
  std::map<std::string, std::map<std::string, std::string> > profiles;  // model key -> property -> value (cache)
  const std::map<std::string, std::string> &profile(const std::string &model);
};

}  // namespace mantle
