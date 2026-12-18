
//
// Pipeline.cpp
//
// Handle a group of object (pipeline)
//

#include <ctime>
#include <assert.h>
#include <sstream>
#include <fstream>
#include <algorithm>
#include <iterator>
#include <valarray>
#include <list>
#include "modules/ImageFilterModule.h"
#include "Pipeline.h"
#include "Factory.h"
#include "Log.h"
#include "Utils.h"

namespace mantle {

LOG_DECLARE("Pipeline");

MODULE_DECLARE_EX(Pipeline, , "native", "Handle object list");
MODULE_CLASSIFY_EX(Pipeline, , "utility", "cpu", "");

// TODO: move to another file
int g_config_delay = 5;

Pipeline::Pipeline() : Module(MANTLE_MODULE_NONE) { MODULE_INIT(); }

Pipeline::~Pipeline() { this->clear(); }

void Pipeline::clear() {
  std::vector<Module *>::iterator it = this->modules.begin();
  this->stop();
  while(it != this->modules.end()) {
    delete *it;
    this->modules.erase(it);
  }
}

Module *Pipeline::firstModule() {
  assert(!this->modules.empty());
  return this->modules[0];
}

Module *Pipeline::lastModule() {
  assert(!this->modules.empty());
  return this->modules[this->modules.size() - 1];
}

void Pipeline::addElement(Module *module) {
  assert(module != nullptr);
  LOG(MANTLE_TRACE, "add <" << module->property("id").asString() << "> to <" << this->property("id").asString() << ">");
  module->owner = this;
  this->modules.push_back(module);
}

void Pipeline::removeElement(Module *module) {
  std::vector<Module *>::iterator it;
  LOG(MANTLE_TRACE, "remove <" << module->property("id").asString() << "> from <" << this->property("id").asString() << ">");
  for(it = this->modules.begin(); it != this->modules.end(); it++) {
    if(*it == module) {
      this->modules.erase(it);
      break;
    }
  }
}

void Pipeline::setInput(DataStream *stream, int n) { this->firstModule()->setInput(stream, n); }

DataStream *Pipeline::getInput(int n) { return this->lastModule()->getInput(n); }

DataStream *Pipeline::getOutput(int n) { return this->lastModule()->getOutput(n); }

int Pipeline::getInputCount() { return this->firstModule()->getInputCount(); }

int Pipeline::getOutputCount() { return this->lastModule()->getOutputCount(); }

DataStreamInfo *Pipeline::getInputInfos(int n) { return this->firstModule()->getInputInfos(n); }

DataStreamInfo *Pipeline::getOutputInfos(int n) { return this->lastModule()->getOutputInfos(n); }

void Pipeline::start() {
  std::vector<Module *>::iterator it;

  LOG(MANTLE_INFO, "Starting pipeline with " << this->modules.size() << " modules");
  Module::start();

  for(it = this->modules.begin(); it != this->modules.end(); it++) {
    LOG(MANTLE_DEBUG, "Starting module: " << (*it)->property("id").asString());
    (*it)->clearErrorText();  // before start(): opening a file or camera in it may fail
    (*it)->start();
  }
  LOG(MANTLE_INFO, "Pipeline started");
}

void Pipeline::stop() {
  std::vector<Module *>::iterator it;

  LOG(MANTLE_INFO, "Stopping pipeline");
  Module::stop();

  for(it = this->modules.begin(); it != this->modules.end(); it++) {
    LOG(MANTLE_DEBUG, "Stopping module: " << (*it)->property("id").asString());
    (*it)->stop();
  }
  LOG(MANTLE_INFO, "Pipeline stopped");
}

void Pipeline::update() {
  // nothing done in pipeline
  return;
}

void Pipeline::poll() {
  std::vector<Module *>::iterator it;

  LOGM(MANTLE_TRACE, "poll");

  for(it = this->modules.begin(); it != this->modules.end(); it++) { (*it)->poll(); }
}

unsigned int Pipeline::size() { return this->modules.size(); }

Module *Pipeline::getModule(unsigned int index) {
  assert(index >= 0);
  assert(index < this->size());

  return this->modules[index];
}

Module *Pipeline::getModuleById(const std::string &id) {
  Module *module = nullptr;
  for(unsigned int i = 0; i < this->size(); i++) {
    module = this->getModule(i);
    if(module->property("id").asString() == id) return module;
  }
  return nullptr;
}

void Pipeline::setGroup(bool group) { this->is_group = group; }

bool Pipeline::isGroup() { return this->is_group; }

bool Pipeline::isPipeline() { return true; }

bool Pipeline::haveError() {
  std::vector<Module *>::iterator it;
  if(!last_internal_error.empty()) return true;
  for(it = this->modules.begin(); it != this->modules.end(); it++) {
    if((*it)->haveError()) return true;
  }
  return false;
}

std::string Pipeline::getLastError() {
  std::vector<Module *>::iterator it;
  if(!last_internal_error.empty()) return last_internal_error;
  for(it = this->modules.begin(); it != this->modules.end(); it++) {
    if((*it)->haveError()) return (*it)->getLastError();
  }
  return "";
}

// create objectname id
// set id key value
// connect out_id out_idx in_id in_idx

#define PIPELINE_PARSE_ERROR(x)                                                 \
  do {                                                                          \
    LOG(MANTLE_ERROR, __LINE__ << "] Error at line " << line_idx << ": " << x); \
    this->clear();                                                              \
    return false;                                                               \
  } while(0);

bool Pipeline::parse(const std::string &filename) {
  std::ifstream f(Utils::resolvePath(filename));
  if(!f.is_open()) {
    LOG(MANTLE_ERROR, "unable to open file <" << filename << ">");
    this->last_internal_error = "unable to open file";
    return false;
  }
  std::ostringstream text;
  text << f.rdbuf();
  return this->parseText(text.str());
}

bool Pipeline::parseText(const std::string &text) {
  std::istringstream lines(text);
  Module::loading = true;
  bool ok = this->parseLines(lines);
  Module::loading = false;
  return ok;
}

bool Pipeline::parseLines(std::istream &f) {
  Module *module1 = nullptr, *module2 = nullptr;
  std::string line;
  int line_idx = 0;
  int inidx = 0, outidx = 0;

  bool datamode = false;
  std::vector<std::valarray<std::string> > data_lateset;
  std::vector<std::valarray<std::string> >::iterator data_lateset_iterator;
  std::string data_id;
  std::ostringstream oss;
  while(!f.eof()) {
    line_idx++;
    getline(f, line);
    if(line.empty()) continue;
    if(line[0] == '#') continue;
    // older files have "pipeline" before each command
    if(!datamode && line.compare(0, 9, "pipeline ") == 0) line.erase(0, 9);

    std::istringstream iss(line);
    std::vector<std::string> tokens;

    std::copy(std::istream_iterator<std::string>(iss), std::istream_iterator<std::string>(),
              std::back_inserter<std::vector<std::string> >(tokens));

    if(tokens.size() <= 1 && datamode == false) PIPELINE_PARSE_ERROR("invalid line command");

    if(tokens[0] == PIPELINE_BOUNDARY) {
      // already in data mode, but get another boundary
      // push the current data in a id
      if(datamode == true) {
        datamode = false;

        // search each property to set
        bool have_set = false;
        do {
          have_set = false;
          for(data_lateset_iterator = data_lateset.begin(); data_lateset_iterator != data_lateset.end(); data_lateset_iterator++) {
            if((*data_lateset_iterator)[2] == data_id) {
              module1 = this->getModuleById((*data_lateset_iterator)[0]);
              if(module1 == nullptr) PIPELINE_PARSE_ERROR("unable to find module with id " << tokens[2]);
              module1->property((*data_lateset_iterator)[1]).set(oss.str());
              module1->property((*data_lateset_iterator)[1]).setText(true);

              if(module1->haveError()) PIPELINE_PARSE_ERROR("module error:" << module1->getLastError());

              // erase current var
              have_set = true;
              data_lateset.erase(data_lateset_iterator);
              break;
            }
          }
        } while(have_set);

        oss.str("");
      }

      // if we have more than one token, restart data mode
      if(tokens.size() == 2) {
        datamode = true;
        data_id = tokens[1];
      }
      continue;
    }

    if(datamode == true) {
      // we are in data mode, and we don't have boundary, push data.
      oss << line << "\n";
      continue;
    }

    if(tokens[0] == "config") {
      if(tokens.size() < 3) PIPELINE_PARSE_ERROR("not enough parameters");
      if(tokens[1] == "delay") g_config_delay = atoi(tokens[2].c_str());
    } else if(tokens[0] == "create") {
      if(tokens.size() != 3) PIPELINE_PARSE_ERROR("not enough parameters");

      module1 = this->getModuleById(tokens[2]);
      if(module1 != nullptr) PIPELINE_PARSE_ERROR("id already used");

      module1 = Factory::getInstance()->create(tokens[1]);
      if(module1 == nullptr) PIPELINE_PARSE_ERROR("unknown module " << tokens[1]);

      if(module1->haveError()) PIPELINE_PARSE_ERROR("module error:" << module1->getLastError());

      module1->property("id").set(tokens[2]);
      module1->property("id").setReadOnly(true);

      if(module1->haveError()) PIPELINE_PARSE_ERROR("module error:" << module1->getLastError());

      this->addElement(module1);

    } else if(tokens[0] == "set") {
      if(tokens.size() < 3) PIPELINE_PARSE_ERROR("not enough parameters");

      module1 = this->getModuleById(tokens[1]);
      if(module1 == nullptr) PIPELINE_PARSE_ERROR("unable to find module with id " << tokens[1]);

      // the value is the rest of the line: may contain spaces, optionally "quoted"
      std::string value;
      {
        std::istringstream vs(line);
        std::string skip;
        for(int k = 0; k < 3; k++) vs >> skip;
        std::getline(vs, value);
        size_t a = value.find_first_not_of(" \t\r");
        size_t b = value.find_last_not_of(" \t\r");
        value = (a == std::string::npos) ? "" : value.substr(a, b - a + 1);
        if(value.size() >= 2 && value[0] == '"' && value[value.size() - 1] == '"') value = value.substr(1, value.size() - 2);
      }
      // FaceAge and FaceEdit: 'every_frame' used to be 'wait'
      if(tokens[2] == "wait" && module1->getProperties().count("wait") == 0) tokens[2] = "every_frame";
      module1->property(tokens[2]).set(value);

      if(module1->haveError()) PIPELINE_PARSE_ERROR("module error:" << module1->getLastError());

    } else if(tokens[0] == "settext") {
      if(tokens.size() != 4) PIPELINE_PARSE_ERROR("not enough parameters");

      std::string vals[3];
      vals[0] = tokens[1];
      vals[1] = tokens[2];
      vals[2] = tokens[3];
      std::valarray<std::string> value(vals, 3);
      data_lateset.push_back(value);

    } else if(tokens[0] == "connect") {
      if(tokens.size() != 5) PIPELINE_PARSE_ERROR("not enough parameters");

      module1 = this->getModuleById(tokens[1]);
      if(module1 == nullptr) PIPELINE_PARSE_ERROR("unable to find module with id " << tokens[1]);

      module2 = this->getModuleById(tokens[3]);
      if(module2 == nullptr) PIPELINE_PARSE_ERROR("unable to find module with id " << tokens[3]);

      outidx = atoi(tokens[2].c_str());
      inidx = atoi(tokens[4].c_str());

      // image filters used to have a second output for grayscale results
      if(outidx == 1 && module1->getOutput(1) == nullptr && dynamic_cast<ImageFilterModule *>(module1) != nullptr) outidx = 0;

      module2->setInput(module1->getOutput(outidx), inidx);

      if(module1->haveError()) PIPELINE_PARSE_ERROR("module error:" << module1->getLastError());

      if(module2->haveError()) PIPELINE_PARSE_ERROR("module error:" << module2->getLastError());

    } else
      PIPELINE_PARSE_ERROR("unknown command: " << tokens[0]);
  }
  return true;
}

std::string Pipeline::serializeCreation() {
  std::ostringstream oss;
  char buf[128];
  time_t tt = time(nullptr);
  struct tm *tm = localtime(&tt);
  strftime(buf, sizeof(buf) - 1, "%x %X", tm);

  oss << "# ================================================================" << std::endl;
  oss << "# PIPELINE AUTOGENERATED on " << buf << std::endl;
  oss << "# ================================================================" << std::endl;
  oss << "" << std::endl;

  // export modules and their properties
  std::vector<Module *>::iterator it;
  for(it = this->modules.begin(); it != this->modules.end(); it++) (*it)->serializeCreation(oss, false);

  // now do connections, once all modules have been created
  std::vector<Module *>::iterator mod;
  for(mod = this->modules.begin(); mod != this->modules.end(); mod++) (*mod)->serializeConnections(oss);

  // export data from module (big properties)
  for(it = this->modules.begin(); it != this->modules.end(); it++) (*it)->serializeCreation(oss, true);

  return oss.str();
}

}  // namespace mantle
