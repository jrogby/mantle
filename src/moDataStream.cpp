
#include <assert.h>

#include "moDataStream.h"
#include "moModule.h"
#include "moUtils.h"

bool moDataStreamInfo::isStreamValid(moDataStream *stream) {
	if ( stream == NULL )
		return false;
	if ( this->type == "*" )
		return true;
	return moUtils::inList(stream->getFormat(), this->type, ",");
}

moDataStream::moDataStream(std::string format) {
	this->format = format;
	this->data	 = NULL;
	this->mtx	 = new pt::mutex();
}

moDataStream::~moDataStream() {
	delete this->mtx;
}

std::string moDataStream::getFormat() {
	return this->format;
}

void moDataStream::setFormat(const std::string &format) {
	this->format = format;
}

void moDataStream::lock() {
	this->mtx->lock();
}

void moDataStream::unlock() {
	this->mtx->unlock();
}

void moDataStream::push(void *data) {
	this->lock();
	this->data = data;
	this->seq = moModule::currentSeq();
	this->push_epoch = moModule::export_epoch.load();
	this->unlock();

	this->notifyObservers();
}

void moDataStream::checkEpoch() {
	if ( this->consumed_epoch != moModule::export_epoch ) {
		this->consumed_epoch = moModule::export_epoch;
		this->consumed.clear();
	}
}

void moDataStream::markConsumed(moModule *module, long seq) {
	std::lock_guard<std::mutex> lk(this->consumed_mtx);
	this->checkEpoch();
	long &c = this->consumed[module];
	if ( seq > c )
		c = seq;
}

bool moDataStream::consumedByAll(long seq) {
	if ( seq <= 0 )
		return true;
	// pushed before this export started (live mode): consumers already took
	// it then, and the consumed map was reset, so nobody would ever report it
	if ( this->push_epoch != moModule::export_epoch )
		return true;
	std::lock_guard<std::mutex> lk(this->consumed_mtx);
	this->checkEpoch();
	for ( moModule *m : this->observers ) {
		// previews (internal), stopped and bypassed modules don't hold frames back
		if ( m->isInternal() || !m->isStarted() || m->isBypassed() )
			continue;
		std::map<moModule*, long>::iterator it = this->consumed.find(m);
		if ( it == this->consumed.end() || it->second < seq )
			return false;
	}
	return true;
}

void moDataStream::clear(void *data) {
	this->lock();
	if ( this->data == data )
		this->data = NULL;
	this->unlock();
}

void moDataStream::addObserver(moModule *module) {
	this->observers.push_back(module);
}

void moDataStream::removeObserver(moModule *module) {
	std::vector<moModule *>::iterator it;
	// FIXME lock needed ?
	for ( it = this->observers.begin(); it != this->observers.end(); it++ ) {
		if ( *it != module )
			continue;
		this->observers.erase(it);
		return;
	}
}

void moDataStream::notifyObservers() {
	std::vector<moModule *>::iterator it;
	for ( it = this->observers.begin(); it != this->observers.end(); it++ ) {
		(*it)->lock();
		(*it)->receiveData(this);
		(*it)->unlock();
	}
}

void *moDataStream::getData() {
	return this->data;
}

unsigned int moDataStream::getObserverCount() {
	return this->observers.size();
}

moModule *moDataStream::getObserver(unsigned int index) {
	assert( index >= 0 && index < this->observers.size() );
	return this->observers[index];
}

void moDataStream::removeObservers() {
	std::vector<moModule *>::iterator it;

restartremove:;
	for ( it = this->observers.begin(); it != this->observers.end(); it++ ) {
		for ( int i = 0; i < (*it)->getInputCount(); i++ ) {
			if ( (*it)->getInput(i) == this ) {
				(*it)->setInput(NULL, i);
				// the list have been altered, must restart from scratch
				goto restartremove;
			}
		}
	}

	this->observers.clear();
}
