
#pragma once

#include <string>
#include <map>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include "Property.h"

namespace mantle {

class DataStream;
class DataStreamInfo;
class Pipeline;

typedef struct {
  double average_fps;
  double average_process_time;
  double average_wait_time;
  double total_process_time;
  double total_wait_time;
  unsigned long long total_process_frame;

  // used for calculation of fps and update time
  unsigned long long _process_frame;
  double _process_time;
  double _wait_time;
  double _last_time;
} mo_module_stats_t;

/*! \brief Declare a new module (create all needed informations) + Log declaration
 *
 * \param name Name of the module
 * \param author Author of the module (native mean not external)
 * \param description Description of the module
 */
#define MODULE_DECLARE(name, author, description) \
  LOG_DECLARE(#name);                             \
  MODULE_DECLARE_EX(name, Module, author, description);

/*! \brief Declare a new module (create all needed informations)
 *
 * \param name Name of the module
 * \param module Postfix of the classname module
 * \param author Author of the module (native mean not external)
 * \param description Description of the module
 */
#define MODULE_DECLARE_EX(name, module, author, description)                \
  static std::string module_name = #name;                                   \
  static std::string module_author = author;                                \
  static std::string module_description = description;                      \
  std::string name##module::getName() { return module_name; }               \
  std::string name##module::getDescription() { return module_description; } \
  std::string name##module::getAuthor() { return module_author; }           \
  Module *factory_create_##name() { return new name##module(); }

/*! \brief Classify a module for the UI (put next to MODULE_DECLARE)
 *
 * \param name Name of the module
 * \param category Task: one of MODULE_CATEGORIES
 * \param engine Where it runs: one of MODULE_ENGINES
 * \param tags Comma-separated preset tags (tests/integration/test_presets.py), may be ""
 */
#define MODULE_CLASSIFY(name, category, engine, tags) MODULE_CLASSIFY_EX(name, Module, category, engine, tags)
#define MODULE_CLASSIFY_EX(name, module, category, engine, tags) \
  std::string name##module::getCategory() { return category; }   \
  std::string name##module::getEngine() { return engine; }       \
  std::string name##module::getTags() { return tags; }

/*! \brief Task categories and engines a module can be classified with */
inline const std::vector<std::string> MODULE_CATEGORIES = {"source", "filter", "detection", "tracking", "face-fx", "output", "utility"};
inline const std::vector<std::string> MODULE_ENGINES = {"cpu", "gpu", "onnx"};

/*! \brief Call initialization of the module (must be inserted in constructor)
 */
#define MODULE_INIT()                                                   \
  this->properties["id"] = new Property(Module::createId(module_name)); \
  LOG(MANTLE_DEBUG, "create object <" << module_name << "> with id <" << this->property("id").asString() << ">");

/*! \brief Declare needed functions for a module (must be inserted at end of a module)
 */
#define MODULE_INTERNALS()              \
 public:                                \
  virtual std::string getName();        \
  virtual std::string getDescription(); \
  virtual std::string getAuthor();      \
  virtual std::string getCategory();    \
  virtual std::string getEngine();      \
  virtual std::string getTags();

enum {
  MANTLE_MODULE_NONE = 0x00000000,   /*< Module have no input/output */
  MANTLE_MODULE_INPUT = 0x00000001,  /*< Module have inputs */
  MANTLE_MODULE_OUTPUT = 0x00000002, /*< Module have outputs */
  MANTLE_MODULE_GUI = 0x00000004,    /*< Module have a GUI */
};

/*! \brief Base class for all modules
 */
class Module {
 public:
  /*! \brief Instance a module
	 *
	 * \param capabilities combine flags from MANTLE_MODULE_*
	 *
	 * \return an instance of Module()
	 */
  Module(unsigned int capabilities);

  /*! \brief Free the module
	 */
  virtual ~Module();

  /*! \brief Declare an input (only at init time.)
	 */
  void declareInput(int n, DataStream **storage, DataStreamInfo *info);

  /*! \brief Declare an output (only at init time.)
	 */
  void declareOutput(int n, DataStream **storage, DataStreamInfo *info);

  /*! \brief Connect an input from an existing DataStream
	 *
	 * \param stream instance of a DataStream()
	 * \param n index of the input to connect
	 */
  virtual void setInput(DataStream *stream, int n = 0);

  /*! \brief Get a input data stream
	 *
	 * \param n index of the input to get
	 *
	 * \return the selected input.
	 */
  virtual DataStream *getInput(int n = 0);

  /*! \brief Get a output data stream
	 *
	 * \param n index of the output to get
	 *
	 * \return the selected output.
	 */
  virtual DataStream *getOutput(int n = 0);

  /*! \brief Get the input index at which the data stream is attached
	 *
	 * \param ds datastream which is connected to the module
	 *
	 * \return the input index at which ds is connected, -1 if it is not connected
	 */
  virtual int getInputIndex(DataStream *stream);

  /*! \brief Get the output index at which the data stream is attached
	 *
	 * \param ds datastream which is connected to the module
	 *
	 * \return the output index at which ds is connected, -1 if it is not connected
	 */
  virtual int getOutputIndex(DataStream *stream);

  /*! \brief Get number of input stream
	 */
  virtual int getInputCount();

  /*! \brief Get number of output stream
	 */
  virtual int getOutputCount();

  /*! \brief Update the type of an output
	 */
  virtual void setInputType(int n, const std::string &type);

  /*! \brief Update the type of an output
	 */
  virtual void setOutputType(int n, const std::string &type);

  /*! \brief Get informations about input stream
	 *
	 * \param n index of the input to get
	 *
	 * \return an instance of DataStreamInfo()
	 */
  virtual DataStreamInfo *getInputInfos(int n = 0);

  /*! \brief Get informations about output stream
	 *
	 * \param n index of the output to get
	 *
	 * \return an instance of DataStreamInfo()
	 */
  virtual DataStreamInfo *getOutputInfos(int n = 0);

  /*! \brief Start the module
	 */
  virtual void start();

  /*! \brief Stop the module
	 */
  virtual void stop();

  /*! \brief Update the module
	 */
  virtual void update() = 0;

  /*! \brief Poll the module (usually, update() is called if it's not threaded.
	 */
  virtual void poll();

  /*! \brief Lock access to the module data
	 */
  virtual void lock();

  /*! \brief Unlock access to the module data
	 */
  virtual void unlock();

  /*! \brief Check if the module is started
	 *
	 * \return true if the module is started, otherwise false
	 */
  virtual bool isStarted();

  /*! \brief Count the time spent in update() so far as wait time instead of processing time
	 * (call right after a blocking read, e.g. a camera waiting for its next frame) */
  void statsMarkWait();

  /*! \brief True if the module processed or waited within the last max_idle seconds */
  bool statsActive(double max_idle = 2.0);

  /*! \brief Call from update() when it produced no frame (e.g. a source waiting
	 * for its next frame): the time counts as waiting, not as a processed frame */
  void statsNoFrame();

  /*! \brief Account the update() that just ran (internal) */
  void statsEndUpdate();

  /*! \brief Short live status shown in the GUI (e.g. recording progress); empty = none */
  virtual std::string statusText();

  /*! \brief One line on what the module runs (model, engine), for InfoOverlay.
	 * Default: its preset/detector/model/backend properties, where present */
  virtual std::string infoText();

  /*! \brief Remember every property's value as its default (Factory, right after construction) */
  void captureDefaults();
  /*! \brief Default of a property: from the loaded model's profile when it has one,
	 * else the value the module was created with. False if none (or not resettable) */
  bool propertyDefault(const std::string &name, std::string &out);
  /*! \brief Back to the default; reset all: every resettable property, in creation
	 * order (preset/model first), and the per-model memory */
  bool resetProperty(const std::string &name);
  void resetAll();

  /*! \brief Put properties into a GUI section (e.g. "Model", "Advanced") */
  void setPropertyGroup(const std::string &group, std::initializer_list<const char *> keys);
  /*! \brief GUI shows these properties only when 'cond' holds (see Property::setShowIf) */
  void setPropertyShowIf(const std::string &cond, std::initializer_list<const char *> keys);

  /*! \brief Average processing time per frame in seconds, as shown in the GUI.
	 * Modules doing their work outside update() (e.g. on a worker thread) override it */
  virtual double processTime();

  /*! \brief Bypass: the module does no processing, incoming images are passed
	 * through unchanged to its output of the same type (modules with inputs only) */
  bool isBypassed();

  /*! \brief Export (a VideoWriter records a video file): every frame is
	 * processed by every module, frames overlap between threaded modules.
	 * Set by the Video source. Outside export, modules work on the newest frame. */
  static std::atomic<bool> export_mode;
  /*! \brief Incremented when an export starts: frame bookkeeping from earlier runs is dropped */
  static std::atomic<long> export_epoch;

  /*! \brief Pause: sources stop reading and hold their last frame. They push
	 * it again whenever refresh_gen changes (a property, connection or module
	 * changed), so edits show on the paused frame. */
  static std::atomic<bool> paused;
  /*! \brief A pipeline file is being loaded: its 'set' lines restore saved
	 * values, so modules must not fill in defaults of their own meanwhile */
  static std::atomic<bool> loading;
  static std::atomic<long> refresh_gen;
  static void requestRefresh() { refresh_gen++; }

  /*! \brief Frame number of the update running on this thread (stamped on pushes) */
  static long currentSeq();
  static void setCurrentSeq(long seq);

  /*! \brief Call from update() once the inputs are copied: upstream modules may
	 * then overwrite them with the next frame (otherwise marked when update() returns) */
  void inputsCopied();

  /*! \brief Deliver data from an input stream: notifyData(), or the pass-through when bypassed (internal) */
  void receiveData(DataStream *source);

  /*! \brief Progress of a finite job (0..1), negative when there is none */
  virtual double progress();

  /*! \brief Check if the module is an internal module
	 *
	 * \return true if the module is an internal one.
	 */
  virtual bool isInternal();

  /*! \brief Get a property from the module
	 * If the property not exist, it will be automaticly created
	 *
	 * \param name name of the property to lookup
	 *
	 * \return return the reference of the property
	 */
  Property &property(std::string name);

  /*! \brief Get all properties
	 */
  std::map<std::string, Property *> &getProperties();

  /*! \brief Get capabilities flags
	 */
  unsigned int getCapabilities();

  /*! \brief Get the name of the module
	 */
  virtual std::string getName() = 0;

  /*! \brief Get the description of the module
	 */
  virtual std::string getDescription() = 0;

  /*! \brief Get the author of the module
	 */
  virtual std::string getAuthor() = 0;

  /*! \brief Task category (MODULE_CATEGORIES), engine (MODULE_ENGINES) and comma-separated tags
	 */
  virtual std::string getCategory() { return "utility"; }
  virtual std::string getEngine() { return "cpu"; }
  virtual std::string getTags() { return ""; }

  /*! \brief Show on console all information on the module
	 */
  void describe();

  /*! \brief Get last error message, once called, it will reset the error state
	 */
  virtual std::string getLastError();

  /*! \brief Indicate if the module have an error
	 */
  virtual bool haveError();

  /*! \brief Export setup of the module to a file
	 */
  virtual bool serializeCreation(std::ostringstream &oss, bool do_data);

  /*! \brief Export connections of the module to a file
	 */
  virtual bool serializeConnections(std::ostringstream &oss);

  /*! \brief Receive some feedback on the configuration ui
	 */
  virtual void guiFeedback(const std::string &type, double x, double y);

  /*! \brief Build the gui
	 */
  virtual void guiBuild();

  /*! \brief Get instruction about how to draw the GUI
	 */
  std::vector<std::string> &getGui();

  /*! \brief Notify gui to rebuild itself
	 */
  void notifyGui();

  /*! \brief Module statistics
	 */
  mo_module_stats_t stats{};

  /*! \brief Cached 'bypass' property (set by its callback) */
  std::atomic<bool> bypass{false};

 private:
  /*! \brief Capabilities flags
	 */
  unsigned int capabilities;

  /*! \brief Boolean to store if the module is started or not
	 */
  std::atomic<bool> is_started;
  std::atomic<bool> start_pending{false};  // got input before it was started: poll() starts it

  /*! \brief Indicate if error exist on module
	 */
  bool is_error;

  /*! \brief Store the last error message
	 */
  std::string error_msg;

  /*! \brief Last error shown in the GUI: kept until the module restarts or a property changes */
  std::string shown_error;
  std::mutex shown_error_mtx;

  /*! \brief Worker thread (use_thread): runs update() each time notifyUpdate() wakes it
	 */
  std::thread thread;
  std::atomic<bool> thread_quit{false};
  std::mutex wake_mtx;
  std::condition_variable wake;
  void threadLoop();

  /*! \brief Boolean to indicate if we use thread or not
	 */
  bool use_thread;

  /*! \brief Boolean to known if we need to call update or not
	 */
  std::atomic<bool> need_update;

  /*! \brief Export scheduling, see runUpdate() */
  void runUpdate(bool threaded);
  bool inputsInSync(long &seq);
  bool outputsConsumed(bool wait);
  std::mutex defer_mtx;
  bool in_update;
  bool inputs_marked;
  long run_seq;  // frame of the running / last update
  long last_run_seq;
  long seq_epoch;
  std::vector<DataStream *> deferred;  // data that arrived during update()

  /*! \brief Pass-through buffers per output index (cv::Mat*), see receiveData() */
  std::map<int, void *> bypass_bufs;

  /*! \brief update() reported that it produced no frame */
  bool stats_noframe;

  /*! \brief Boolean to known if the gui must be rebuild
	 */
  bool need_gui_build;

  /*! \brief Mutex to protect part of the module
	 */
  std::mutex mtx;

 protected:
  /*! \brief Pipeline that own the module
	 */
  Module *owner;

  /*! \brief Indicate if the module is internal to mantle
	 *         and must not be exported.
	 */
  bool is_internal;

  /*! \brief Call it if you want to notify to call update()
	 */
  /*! \brief Like notifyUpdate(), for a source that asks for its next poll
	 *         every pass (Video, Camera): does not wake the main loop, which
	 *         would then never sleep
	 */
  void schedulePoll();

  virtual void notifyUpdate();

  /*! \brief Input mapping
	 */
  std::map<int, DataStream **> input_map;

  /*! \brief Output mapping
	 */
  std::map<int, DataStream **> output_map;

  /*! \brief Input informations
	 */
  std::map<int, DataStreamInfo *> input_infos;

  /*! \brief Output informations
	 */
  std::map<int, DataStreamInfo *> output_infos;

  /*! \brief Properties storage
	 */
  std::map<std::string, Property *> properties;
  friend class ModelSettings;
  friend class OnnxModel;
  std::map<std::string, std::string> defaults;
  class ModelSettings *model_settings = nullptr;  // set by ModelSettings

  /*! \brief Indicate if the module is a pipeline
	 *
	 * \return true if it's a pipeline, otherwise false
	 */
  virtual bool isPipeline();

  /*! \brief Notify the module that an input data stream have been updated
	 *
	 * \param source instance of the updated data stream
	 */
  virtual void notifyData(DataStream *source);

  /*! \brief Set the error state on the class
	 */
  void setError(const std::string &msg);

 public:
  /*! \brief Error to show in the GUI ("" if none), see shown_error */
  std::string errorText();
  void clearErrorText();

 protected:
  /*! \brief Create a uniq id for the instance of the class
	 *
	 * \param base name of the class to use it
	 */
  static std::string createId(std::string base);

  /*! \brief Storage for GUI instruction
	 */
  std::vector<std::string> gui;

  friend class DataStream;
  friend class Pipeline;
};

}  // namespace mantle
