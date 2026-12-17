
#pragma once

#include <istream>
#include <vector>
#include <string>
#include "Module.h"

namespace mantle {

// pause between two rounds of the main loop in ms (pipeline file: "config delay")
extern int g_config_delay;

#define PIPELINE_BOUNDARY "=============================="

class Pipeline : public Module {
 public:
  Pipeline();
  virtual ~Pipeline();

  virtual void setInput(DataStream *stream, int n = 0);
  virtual DataStream *getInput(int n = 0);
  virtual DataStream *getOutput(int n = 0);

  virtual void addElement(Module *module);
  virtual void removeElement(Module *module);

  virtual int getInputCount();
  virtual int getOutputCount();
  virtual DataStreamInfo *getInputInfos(int n = 0);
  virtual DataStreamInfo *getOutputInfos(int n = 0);

  virtual void start();
  virtual void stop();
  virtual void update();
  virtual void poll();
  virtual void clear();

  Module *firstModule();
  Module *lastModule();
  Module *getModule(unsigned int index);
  Module *getModuleById(const std::string &id);
  unsigned int size();

  virtual void setGroup(bool group = true);
  virtual bool isGroup();
  virtual bool isPipeline();

  /*! \brief Get last error message, once called, it will reset the error state
	 */
  virtual std::string getLastError();

  /*! \brief Indicate if the module have an error
	 */
  virtual bool haveError();

  /*! \brief Dump the pipeline into a file
	 */
  virtual std::string serializeCreation();

  /*! \brief Parse a file, and inject to the current pipeline
	 */
  bool parse(const std::string &filename);

  /*! \brief Same, for the content of a pipeline file
	 */
  bool parseText(const std::string &text);

 private:
  bool parseLines(std::istream &f);

  std::vector<Module *> modules;
  bool is_group{};
  std::string last_internal_error;

  MODULE_INTERNALS();
};

}  // namespace mantle
