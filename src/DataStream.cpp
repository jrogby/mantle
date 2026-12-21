
#include <assert.h>

#include "DataStream.h"
#include "Module.h"
#include "Utils.h"

namespace mantle {

bool DataStreamInfo::isStreamValid(DataStream *stream) {
  if(stream == nullptr) return false;
  if(this->type == "*") return true;
  return Utils::inList(stream->getFormat(), this->type, ",");
}

DataStream::DataStream(std::string format) {
  this->format = format;
  this->data = nullptr;
}

DataStream::~DataStream() {}

std::string DataStream::getFormat() { return this->format; }

void DataStream::setFormat(const std::string &format) { this->format = format; }

void DataStream::lock() { this->mtx.lock(); }

void DataStream::unlock() { this->mtx.unlock(); }

void DataStream::push(void *data) {
  this->lock();
  this->data = data;
  this->seq = Module::currentSeq();
  this->push_epoch = Module::export_epoch.load();
  this->unlock();

  this->notifyObservers();
}

void DataStream::pushList(DataGenericList &published, DataGenericList &next) {
  this->lock();
  published.swap(next);
  this->unlock();
  this->push(&published);
  for(auto *item : next) delete item;
  next.clear();
}

void DataStream::checkEpoch() {
  if(this->consumed_epoch != Module::export_epoch) {
    this->consumed_epoch = Module::export_epoch;
    this->consumed.clear();
  }
}

void DataStream::markConsumed(Module *module, long seq) {
  std::lock_guard<std::mutex> lk(this->consumed_mtx);
  this->checkEpoch();
  long &c = this->consumed[module];
  if(seq > c) c = seq;
}

bool DataStream::consumedByAll(long seq) {
  if(seq <= 0) return true;
  // pushed before this export started (live mode): consumers already took
  // it then, and the consumed map was reset, so nobody would ever report it
  if(this->push_epoch != Module::export_epoch) return true;
  std::lock_guard<std::mutex> lk(this->consumed_mtx);
  this->checkEpoch();
  for(Module *m : this->observers) {
    // previews (internal), stopped and bypassed modules don't hold frames back
    if(m->isInternal() || !m->isStarted() || m->isBypassed()) continue;
    std::map<Module *, long>::iterator it = this->consumed.find(m);
    if(it == this->consumed.end() || it->second < seq) return false;
  }
  return true;
}

void DataStream::clear(void *data) {
  this->lock();
  if(this->data == data) this->data = nullptr;
  this->unlock();
}

void DataStream::addObserver(Module *module) { this->observers.push_back(module); }

void DataStream::removeObserver(Module *module) {
  std::vector<Module *>::iterator it;
  // FIXME lock needed ?
  for(it = this->observers.begin(); it != this->observers.end(); it++) {
    if(*it != module) continue;
    this->observers.erase(it);
    return;
  }
}

void DataStream::notifyObservers() {
  std::vector<Module *>::iterator it;
  for(it = this->observers.begin(); it != this->observers.end(); it++) {
    (*it)->lock();
    (*it)->receiveData(this);
    (*it)->unlock();
  }
}

void *DataStream::getData() { return this->data; }

unsigned int DataStream::getObserverCount() { return this->observers.size(); }

Module *DataStream::getObserver(unsigned int index) {
  assert(index >= 0 && index < this->observers.size());
  return this->observers[index];
}

void DataStream::removeObservers() {
  std::vector<Module *>::iterator it;

restartremove:;
  for(it = this->observers.begin(); it != this->observers.end(); it++) {
    for(int i = 0; i < (*it)->getInputCount(); i++) {
      if((*it)->getInput(i) == this) {
        (*it)->setInput(nullptr, i);
        // the list have been altered, must restart from scratch
        goto restartremove;
      }
    }
  }

  this->observers.clear();
}

}  // namespace mantle
