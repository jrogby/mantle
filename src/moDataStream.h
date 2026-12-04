
#ifndef MO_DATA_STREAM_H
#define MO_DATA_STREAM_H

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "pasync.h"

class moModule;
class moDataStream;

class moDataStreamInfo {
public:
	moDataStreamInfo(const std::string &name,
					 const std::string &type,
					 const std::string &description = "") {
		this->name = name;
		this->type = type;
		this->description = description;
	};

	std::string getName() {
		return this->name;
	}

	std::string getType() {
		return this->type;
	}

	std::string getDescription() {
		return this->description;
	}

	void setType(const std::string &type) {
		this->type = type;
	}

	void setDescription(const std::string &description) {
		this->description = description;
	}

	bool isStreamValid(moDataStream *stream);

protected:
	std::string name;
	std::string type;
	std::string description;
};

class moDataStream {
	
public:
	moDataStream(std::string format); 
	virtual ~moDataStream();
	
	void addObserver(moModule *module);
	void removeObserver(moModule *module);
	void removeObservers();
	unsigned int getObserverCount();
	moModule *getObserver(unsigned int index);

	void push(void *data);
	// Forget 'data' (if it is the current data) under the lock, so readers in
	// other threads never see it again. Call before freeing a pushed buffer.
	void clear(void *data);
	void *getData();

	void lock();
	void unlock();

	std::string getFormat();
	void setFormat(const std::string& format);

	// Frame numbers (export): every push carries the frame number of the
	// update that produced it (moModule::currentSeq()); consumers report the
	// frame they copied so the producer knows when it may push the next one.
	long getSeq() { return this->seq; }
	void markConsumed(moModule *module, long seq);
	// every observer that takes part in the export copied frame 'seq'
	bool consumedByAll(long seq);
	
protected:
	std::string format;
	void *data;
	std::vector<moModule*> observers;
	pt::mutex *mtx;
	std::atomic<long> seq{0};
	std::atomic<long> push_epoch{-1};   // export epoch of the last push
	std::mutex consumed_mtx;
	std::map<moModule*, long> consumed;
	long consumed_epoch = -1;
	void checkEpoch();   // consumed_mtx held

	void notifyObservers();
};

#endif

