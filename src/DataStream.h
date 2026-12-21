
#pragma once

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "DataGenericContainer.h"

namespace mantle {

class Module;
class DataStream;

class DataStreamInfo {
 public:
  DataStreamInfo(const std::string &name, const std::string &type, const std::string &description = "") {
    this->name = name;
    this->type = type;
    this->description = description;
  };

  std::string getName() { return this->name; }

  std::string getType() { return this->type; }

  std::string getDescription() { return this->description; }

  void setType(const std::string &type) { this->type = type; }

  void setDescription(const std::string &description) { this->description = description; }

  bool isStreamValid(DataStream *stream);

 protected:
  std::string name;
  std::string type;
  std::string description;
};

class DataStream {
 public:
  DataStream(std::string format);
  virtual ~DataStream();

  void addObserver(Module *module);
  void removeObserver(Module *module);
  void removeObservers();
  unsigned int getObserverCount();
  Module *getObserver(unsigned int index);

  void push(void *data);
  // Forget 'data' (if it is the current data) under the lock, so readers in
  // other threads never see it again. Call before freeing a pushed buffer.
  void clear(void *data);
  void *getData();
  // Push a list built for this frame. 'next' is swapped into 'published' (the
  // list this stream points to) under the lock, so readers in other threads
  // never see it change; the previous frame's items are freed and 'next' is
  // left empty for the next frame.
  void pushList(DataGenericList &published, DataGenericList &next);

  void lock();
  void unlock();

  std::string getFormat();
  void setFormat(const std::string &format);

  // Frame numbers (export): every push carries the frame number of the
  // update that produced it (Module::currentSeq()); consumers report the
  // frame they copied so the producer knows when it may push the next one.
  long getSeq() { return this->seq; }

  // The producer never writes into an image after pushing it (each push is a
  // new buffer, or one that never changes): consumers may keep a shallow copy
  // instead of cloning it. Set by the producer; false unless checked.
  void setImmutable(bool on) { this->immutable_data = on; }
  bool immutable() const { return this->immutable_data; }
  void markConsumed(Module *module, long seq);
  // every observer that takes part in the export copied frame 'seq'
  bool consumedByAll(long seq);

 protected:
  std::string format;
  void *data;
  std::vector<Module *> observers;
  std::mutex mtx;
  std::atomic<long> seq{0};
  bool immutable_data = false;
  std::atomic<long> push_epoch{-1};  // export epoch of the last push
  std::mutex consumed_mtx;
  std::map<Module *, long> consumed;
  long consumed_epoch = -1;
  void checkEpoch();  // consumed_mtx held

  void notifyObservers();
};

}  // namespace mantle
