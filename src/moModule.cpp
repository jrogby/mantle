#include <algorithm>
#include <unistd.h>

#include <stdlib.h>
#include <assert.h>
#include <sstream>
#include <iostream>
#include <errno.h>
#include <string.h>

#include "pasync.h"

#include "moModule.h"
#include "moPipeline.h"
#include "moDataStream.h"
#include "moLog.h"
#include "moThread.h"
#include "moUtils.h"
#include "moOpenCVCompat.h"

LOG_DECLARE("Module");

static unsigned int idcount = 0;

// callback called when the property gui_feedback is changed.
static void module_gui_feedback_cb(moProperty *property, void *userdata) {
	assert( property != NULL );
	assert( userdata != NULL );
	moModule *module = NULL;
	std::vector<std::string> tokens;

	// split the value in 3 (type, x, y)
	std::string s = property->asString();
	if ( s == "" )
		return;

	tokens = moUtils::tokenize(s, ";");
	if ( tokens.size() != 3 )
		return;

	module = static_cast<moModule *>(userdata);
	module->guiFeedback(
		tokens[0],
		atof(tokens[1].c_str()),
		atof(tokens[2].c_str())
	);
}

static void stats_init(mo_module_stats_t *s) {
	s->_last_time = moUtils::time();
}

static void stats_wait(mo_module_stats_t *s) {
	double curtime = moUtils::time();
	s->_wait_time += curtime - s->_last_time;
	s->_last_time = curtime;
}

// close the current 1 s period: averages over the frames processed in it
static void stats_roll(mo_module_stats_t *s) {
	if ( (s->_process_time + s->_wait_time) <= 1. )
		return;
	if ( s->_process_frame > 0 ) {
		// average is on the last period
		s->average_process_time	= s->_process_time / (double)s->_process_frame;
		s->average_wait_time	= s->_wait_time / (double)s->_process_frame;
		s->average_fps			= (double)s->_process_frame / (
				s->_process_time + s->_wait_time);
	} else {
		// a whole period without a frame (source waiting, ended, ...)
		s->average_process_time	= 0;
		s->average_wait_time	= 0;
		s->average_fps			= 0;
	}

	// update totals
	s->total_wait_time		+= s->_wait_time;
	s->total_process_time	+= s->_process_time;
	s->total_process_frame	+= s->_process_frame;

	// reset period
	s->_process_frame		= 0;
	s->_process_time		= 0;
	s->_wait_time			= 0;
}

static void stats_process(mo_module_stats_t *s) {
	double curtime = moUtils::time();
	s->_process_time += curtime - s->_last_time;
	s->_last_time = curtime;
	s->_process_frame ++;
	stats_roll(s);
}

std::atomic<bool> moModule::export_mode{false};
std::atomic<long> moModule::export_epoch{0};
static thread_local long tl_seq = 0;

long moModule::currentSeq() {
	return tl_seq;
}

void moModule::setCurrentSeq(long seq) {
	tl_seq = seq;
}

static void bypassChanged(moProperty *prop, void *inst) {
	static_cast<moModule*>(inst)->bypass = prop->asBool();
}

bool moModule::isBypassed() {
	// a module without inputs has nothing to pass through
	return this->bypass && this->getInputCount() > 0;
}

void moModule::receiveData(moDataStream *source) {
	if ( !this->isBypassed() ) {
		bool exporting = export_mode && !this->is_internal;
		if ( exporting ) {
			// busy with an earlier frame: deliver after update() so data it
			// copied in notifyData (faces, masks) is not replaced mid-frame
			std::lock_guard<std::mutex> lk(this->defer_mtx);
			if ( this->in_update ) {
				if ( std::find(this->deferred.begin(), this->deferred.end(), source) == this->deferred.end() )
					this->deferred.push_back(source);
				return;
			}
		}
		this->notifyData(source);
		// every input counts: runUpdate() waits until all of them carry the same frame
		if ( exporting && this->is_started )
			this->notifyUpdate();
		return;
	}
	if ( source != NULL )
		source->markConsumed(this, source->getSeq());   // passed on synchronously
	if ( source == NULL || source->getFormat() != "cv::Mat" )
		return;   // only images are passed through

	// output for this input: the same index if it has the same type, else the first image output
	int in_idx = this->getInputIndex(source);
	int out_idx = -1;
	for ( int n = 0; n < this->getOutputCount(); n++ ) {
		moDataStream *out = this->getOutput(n);
		if ( out == NULL || out->getFormat() != source->getFormat() )
			continue;
		if ( out_idx < 0 || n == in_idx )
			out_idx = n;
		if ( n == in_idx )
			break;
	}
	if ( out_idx < 0 )
		return;   // sink (display, writer...): bypass = do nothing
	moDataStream *out = this->getOutput(out_idx);

	cv::Mat copy;
	source->lock();
	cv::Mat *src = static_cast<cv::Mat*>(source->getData());
	if ( src != NULL )
		copy = src->clone();
	source->unlock();
	if ( copy.empty() )
		return;

	cv::Mat *&buf = reinterpret_cast<cv::Mat*&>(this->bypass_bufs[out_idx]);
	if ( buf == NULL )
		buf = new cv::Mat();
	out->lock();
	*buf = copy;   // swap under the lock: threaded readers never see a half frame
	out->unlock();
	out->push(buf);
}

// Export: all connected inputs that carry a frame number must carry the same
// one, and it must be newer than the last frame processed.
bool moModule::inputsInSync(long &seq) {
	if ( this->seq_epoch != export_epoch ) {
		this->seq_epoch = export_epoch;
		this->last_run_seq = 0;
	}
	long lo = 0, hi = 0;
	for ( int n = 0; n < this->getInputCount(); n++ ) {
		moDataStream *in = this->getInput(n);
		if ( in == NULL )
			continue;
		long s = in->getSeq();
		if ( s <= 0 ) {
			// connected but nothing arrived yet (upstream still starting): wait for it
			if ( export_mode && in->getData() == NULL && in->getObserverCount() > 0 )
				return false;
			continue;   // not part of the frame flow (e.g. a still image)
		}
		if ( lo == 0 || s < lo ) lo = s;
		if ( s > hi ) hi = s;
	}
	seq = hi;
	if ( hi == 0 )
		return true;   // source module, or no numbered input
	if ( export_mode && lo < hi && lo > this->last_run_seq ) {
		// an input holds a frame this module never ran while another input
		// already moved past it. Only happens when export starts mid-stream
		// (live mode let modules run ahead): that frame can't be completed
		// any more, drop it so its producer may push the next one.
		for ( int n = 0; n < this->getInputCount(); n++ ) {
			moDataStream *in = this->getInput(n);
			if ( in == NULL )
				continue;
			long s = in->getSeq();
			if ( s > this->last_run_seq && s < hi )
				in->markConsumed(this, s);
		}
	}
	return lo == hi && hi > this->last_run_seq;
}

// Export: may this module produce its next frame, i.e. did every consumer
// copy the previous frame of each output? With 'wait', block (worker threads).
bool moModule::outputsConsumed(bool wait) {
	double start = 0;
	bool warned = false;
	for ( ;; ) {
		bool ok = true;
		for ( int n = 0; n < this->getOutputCount() && ok; n++ ) {
			moDataStream *out = this->getOutput(n);
			if ( out != NULL && !out->consumedByAll(out->getSeq()) )
				ok = false;
		}
		if ( ok || !wait || !export_mode || !this->is_started )
			return ok;
		if ( this->thread != NULL && this->thread->wantQuit() )
			return false;
		double now = moUtils::time();
		if ( start == 0 )
			start = now;
		else if ( now - start > 60 ) {
			if ( !warned )
				LOGM(MO_WARNING, "downstream modules did not take the previous frame within 60 s, continuing");
			return true;
		}
		usleep(200);
	}
}

void moModule::runUpdate(bool threaded) {
	long seq = 0;
	bool synced = this->inputsInSync(seq);
	if ( export_mode ) {
		if ( !synced )
			return;   // waiting for the other inputs of this frame
		if ( !this->outputsConsumed(threaded) ) {
			if ( !threaded )
				this->need_update = true;   // main loop: try again next pass
			return;
		}
	}
	tl_seq = seq;
	{
		std::lock_guard<std::mutex> lk(this->defer_mtx);
		this->in_update = true;
		this->inputs_marked = false;
		this->run_seq = seq;
		if ( seq > 0 && export_mode )
			this->last_run_seq = seq;
	}
	stats_wait(&this->stats);
	this->update();
	this->statsEndUpdate();
	if ( !this->inputs_marked )
		this->inputsCopied();

	// data that arrived meanwhile (next frame)
	std::vector<moDataStream*> later;
	{
		std::lock_guard<std::mutex> lk(this->defer_mtx);
		this->in_update = false;
		later.swap(this->deferred);
	}
	for ( moDataStream *in : later ) {
		this->lock();
		this->receiveData(in);
		this->unlock();
	}
}

void moModule::inputsCopied() {
	this->inputs_marked = true;
	for ( int n = 0; n < this->getInputCount(); n++ ) {
		moDataStream *in = this->getInput(n);
		if ( in != NULL )
			in->markConsumed(this, this->run_seq > 0 ? this->run_seq : in->getSeq());
	}
}

void moModule::statsNoFrame() {
	this->stats_noframe = true;
}

void moModule::statsEndUpdate() {
	if ( this->stats_noframe ) {
		// update() had nothing to do (e.g. a source waiting for its next frame)
		this->stats_noframe = false;
		stats_wait(&this->stats);
		stats_roll(&this->stats);
	} else
		stats_process(&this->stats);
}

std::string moModule::statusText() {
	return "";
}

double moModule::processTime() {
	return this->stats.average_process_time;
}

double moModule::progress() {
	return -1;
}

void moModule::statsMarkWait() {
	// reclassify the time spent so far in this update() as waiting (e.g. blocking on a camera)
	stats_wait(&this->stats);
}

bool moModule::statsActive(double max_idle) {
	return this->is_started && this->stats._last_time > 0 &&
		(moUtils::time() - this->stats._last_time) < max_idle;
}

moModule::moModule(unsigned int capabilities) {
	this->capabilities	= capabilities;
	this->is_started	= false;
	this->is_internal	= false;
	this->owner			= NULL;
	this->is_error		= false;
	this->error_msg		= "";
	this->thread		= NULL;
	this->use_thread	= false;
	this->need_update	= false;
	this->stats_noframe	= false;
	this->in_update		= false;
	this->inputs_marked	= false;
	this->run_seq		= 0;
	this->last_run_seq	= 0;
	this->seq_epoch		= 0;
	this->thread_trigger = NULL;
	this->need_gui_build = false;
	this->mtx			= new pt::mutex();

	memset(&this->stats,0,sizeof(mo_module_stats_t));

	this->properties["bypass"] = new moProperty(false, "Skip this module: incoming images go through unchanged to the output of the same type (other outputs are not updated)");
	this->properties["bypass"]->addCallback(bypassChanged, this);
	this->properties["use_thread"] = new moProperty(false, "Run this module in its own worker thread so heavy modules (trackers, detectors) work in parallel with the rest. Takes effect at the next Start; leave off for light filters");

	// create the default properties used for gui
	// the gui_feedback will be formatted as [down|move|up];x;y
	this->properties["gui_feedback"] = new moProperty("", "Internal: mouse feedback from module GUIs");
	this->properties["gui_feedback"]->addCallback(module_gui_feedback_cb, this);
}

moModule::~moModule() {
	this->stop();

	for ( std::map<int, void*>::iterator it = this->bypass_bufs.begin(); it != this->bypass_bufs.end(); it++ )
		delete static_cast<cv::Mat*>(it->second);

	if ( this->output_infos.size() > 0 ) {
		std::map<int, moDataStreamInfo*>::iterator it;
		for ( it = this->output_infos.begin(); it != this->output_infos.end(); it++ )
			delete it->second;
	}

	if ( this->input_infos.size() > 0 ) {
		std::map<int, moDataStreamInfo*>::iterator it;
		for ( it = this->input_infos.begin(); it != this->input_infos.end(); it++ )
			delete it->second;
	}

	if ( this->properties.size() > 0 ) {
		std::map<std::string, moProperty*>::iterator it;
		for ( it = this->properties.begin(); it != this->properties.end(); it++ ) {
			delete (*it).second;
			(*it).second = NULL;
		}
	}

	if ( this->thread_trigger != NULL )
		delete this->thread_trigger;
	delete this->mtx;
}

std::string moModule::createId(std::string base) {
	std::ostringstream oss;
	oss << base << (idcount++);
	return oss.str();
}

unsigned int moModule::getCapabilities() {
	return this->capabilities;
}

int moModule::getInputCount() {
	return this->input_infos.size();
}

int moModule::getOutputCount() {
	return this->output_infos.size();
}

int moModule::getInputIndex(moDataStream *ds) {
	for(int i=0; i < this->getInputCount(); i++){
		if (ds == this->getInput(i))
			return i;
	}
	return -1;
}

int moModule::getOutputIndex(moDataStream *ds){
	for(int i=0; i < this->getOutputCount(); i++){
		if (ds == this->getOutput(i))
			return i;
	}
	return -1;
}

void moModule::notifyData(moDataStream *source) {
}

void _thread_process(moThread *thread) {
	moModule *module = (moModule *)thread->getUserData();
	stats_init(&module->stats);
	while ( !thread->wantQuit() ) {
		if ( !module->needUpdate(true) )
			continue;

		if ( module->isBypassed() )
			continue;   // e.g. a property change asked for a refresh
		module->runUpdate(true);
	}
}

void moModule::start() {
	this->use_thread = this->property("use_thread").asBool();
	// fresh statistics for every run (no stale averages from the previous run)
	memset(&this->stats, 0, sizeof(mo_module_stats_t));
	stats_init(&this->stats);
	if ( this->use_thread ) {
		if ( this->thread_trigger == NULL ) {
			LOGM(MO_TRACE, "create trigger");
			this->thread_trigger = new pt::trigger(true, false);
		}

		LOGM(MO_TRACE, "start thread");
		this->thread = new moThread(_thread_process, this);
		if ( this->thread == NULL ) {
			LOGM(MO_ERROR, "unable to create thread");
			this->setError("Error while creating thread");
			this->use_thread = false;
		} else {
			this->thread->start();
		}
	}

	this->is_started = true;
	LOGM(MO_DEBUG, "start");
}

void moModule::stop() {
	if ( this->use_thread &&  this->thread != NULL ) {
		this->thread->stop();
		this->thread_trigger->post();
		this->thread->waitfor();
		delete this->thread;
		this->thread = NULL;
		this->use_thread = false;
	}

	this->need_update = false;
	this->is_started = false;
	LOG(MO_DEBUG, "stop <" << this->property("id").asString() << ">");
}

void moModule::lock() {
	this->mtx->lock();
}

void moModule::unlock() {
	this->mtx->unlock();
}

bool moModule::isStarted() {
	return this->is_started;
}

bool moModule::isInternal() {
	return this->is_internal;
}

moDataStreamInfo *moModule::getInputInfos(int n) {
	std::map<int, moDataStreamInfo*>::iterator it;
	it = this->input_infos.find(n);
	if ( it == this->input_infos.end() )
		return NULL;
	return it->second;
}

moDataStreamInfo *moModule::getOutputInfos(int n) {
	std::map<int, moDataStreamInfo*>::iterator it;
	it = this->output_infos.find(n);
	if ( it == this->output_infos.end() )
		return NULL;
	return it->second;
}

moProperty &moModule::property(std::string str) {
	std::map<std::string, moProperty*>::iterator it;
	it = this->properties.find(str);
	if ( it == this->properties.end() ) {
		this->properties[str] = new moProperty("", "?? auto created ??");
		return *(this->properties[str]);
	}
	return *it->second;
}

std::map<std::string, moProperty*> &moModule::getProperties() {
	return this->properties;
}

void moModule::describe() {
	std::cout << "Module: " << this->getName() << std::endl;
	std::cout << "Author: " << this->getAuthor() << std::endl;
	std::cout << "Description: " << this->getDescription() << std::endl;

	std::cout << "Capabilities: ";
	if ( this->getCapabilities() & MO_MODULE_INPUT )
		std::cout << "input,";
	if ( this->getCapabilities() & MO_MODULE_OUTPUT )
		std::cout << "output,";
	if ( this->getCapabilities() & MO_MODULE_GUI )
		std::cout << "gui,";
	std::cout << std::endl;

	if ( this->properties.size() > 0 ) {
		std::cout << std::endl;
		std::cout << "Properties: " << std::endl;

		std::map<std::string, moProperty*>::iterator it;
		for ( it = this->properties.begin(); it != this->properties.end(); it++ ) {
			std::cout << " " << (*it).first << ": " \
				<< "type=" << moProperty::getPropertyTypeName((*it).second->getType()) << ", "\
				<< "default=" << (*it).second->asString() \
				<< std::endl;
		}
	}

	if ( this->getCapabilities() & MO_MODULE_INPUT ) {
		std::cout << std::endl;
		std::cout << "Input :" << std::endl;
		for ( int i = 0; i < this->getInputCount(); i++ ) {
			std::cout << " " << i << ": name=" \
				<< this->getInputInfos(i)->getName() << ", type=" \
				<< this->getInputInfos(i)->getType() << ", desc=" \
				<< this->getInputInfos(i)->getDescription() << std::endl;
		}
	}

	if ( this->getCapabilities() & MO_MODULE_OUTPUT ) {
		std::cout << std::endl;
		std::cout << "Output :" << std::endl;
		for ( int i = 0; i < this->getOutputCount(); i++ ) {
			std::cout << " " << i << ": name=" \
				<< this->getOutputInfos(i)->getName() << ", type=" \
				<< this->getOutputInfos(i)->getType() << ", desc=" \
				<< this->getOutputInfos(i)->getDescription() << std::endl;
		}
	}

	std::cout << std::endl;
}

bool moModule::isPipeline() {
	return false;
}

bool moModule::haveError() {
	return this->is_error;
}

void moModule::setError(const std::string& msg) {
	this->error_msg = msg;
	this->is_error = true;
}

std::string moModule::getLastError() {
	std::ostringstream oss;
	this->is_error = false;
	oss << "<" << this->property("id").asString() << "> " << this->error_msg;
	return oss.str();
}

void moModule::poll() {
	if ( this->use_thread )
		return;
	if ( this->needUpdate() && !this->isBypassed() )
		this->runUpdate(false);
}

void moModule::notifyUpdate() {
	// If a module was added AFTER the pipeline was started,
	// start it manually.
	if (!this->is_started)
		// XXX Is this the right place?
		this->start();
	this->need_update = true;
	if ( this->use_thread )
		this->thread_trigger->post();
}

bool moModule::needUpdate(bool lock) {
	if ( this->need_update ) {
		this->need_update = false;
		return true;
	} else if ( lock == false )
		return false;

	// call from a thread
	if ( lock ) {
		assert(this->thread != NULL);
		this->thread_trigger->wait();
	}

	if ( this->need_update ) {
		this->need_update = false;
		return true;
	}

	return false;
}

bool moModule::serializeCreation(std::ostringstream &oss, bool do_data) {
	std::string id = this->property("id").asString();
	std::map<std::string, moProperty*>::iterator it;

	if ( do_data == false ) {

		oss << "pipeline create " << this->getName() << " " << id << std::endl;

		if ( this->properties.size() > 0 ) {
			for ( it = this->properties.begin(); it != this->properties.end(); it++ ) {
				if ( ((*it).second)->isText() ) {
					oss << "pipeline settext " << id << " "
						<< (*it).first << " " << id << "_"
						<< (*it).first << std::endl;
				} else {
					std::string v = ((*it).second)->asString();
					if ( v.find_first_of(" \t") != std::string::npos || v.empty() )
						v = "\"" + v + "\"";
					oss << "pipeline set " << id << " "
						<< (*it).first << " " << v << std::endl;
				}
			}
		}

		oss << "" << std::endl;

	} else {

		if ( this->properties.size() <= 0 )
			return true;

		bool have_text = false;
		for ( it = this->properties.begin(); it != this->properties.end(); it++ ) {
			if ( !((*it).second)->isText() )
				continue;
			have_text = true;
			oss << PIPELINE_BOUNDARY << " " << id << "_"
				<< (*it).first << std::endl
				<< ((*it).second)->asString() << std::endl;
		}
		if ( have_text )
			oss << PIPELINE_BOUNDARY << std::endl;
	}

	return true;
}


bool moModule::serializeConnections(std::ostringstream &oss) {
	std::string id = this->property("id").asString();

	// for every Output Connection that we have
	for ( int i = 0; i < this->getOutputCount(); i++ ) {
		moDataStream* ds = this->getOutput(i);
		if ( ds == NULL )
			continue;

		for ( unsigned int j=0; j < ds->getObserverCount(); j++ ) {
			moModule* observer = ds->getObserver(j);
			if ( observer->isInternal() )
				continue;
			oss << "pipeline connect " << id << " " << i  << " "
				<< observer->property("id").asString() << " "
				<< observer->getInputIndex(ds)<< " " << std::endl;
		}
	}

	return true;
}

//
// Feedback part between GUI and Module
//
// Gui is transmit is information with mouse (down/move/up + position)
// with the property gui_feedback.
//
// Module with MO_MODULE_GUI capability are able to send instruction on the GUI
// Theses instructions are taken with the new /pipeline/gui command
//
// Here is a list of possible instructions:
//   viewport w h;
//   color r g b;
//   text x y label;
//   style <filled|stroke>;
//   rect x y w h;
//   circle x y r;
//   line x1 y1 x2 y2;
//
//
// Theses instructions are very basic, but can be understood by any UI.
// Do not add your instruction without having the approbation of the core team.
//

void moModule::guiFeedback(const std::string& type, double x, double y) {
}

void moModule::guiBuild() {
}

void moModule::notifyGui() {
	this->need_gui_build = true;
}

std::vector<std::string> &moModule::getGui(void) {
	assert(this->getCapabilities() & MO_MODULE_GUI);
	if ( this->need_gui_build ) {
		this->need_gui_build = false;
		this->guiBuild();
	}
	return this->gui;
}

void moModule::declareInput(int n, moDataStream **storage, moDataStreamInfo *info) {
	// FIXME ensure we are not leaking anything before reassign
	assert(info != NULL);
	assert(storage != NULL);
	this->input_map[n] = storage;
	this->input_infos[n] = info;
}

void moModule::declareOutput(int n, moDataStream **storage, moDataStreamInfo *info) {
	// FIXME ensure we are not leaking anything before reassign
	assert(info != NULL);
	assert(storage != NULL);
	this->output_map[n] = storage;
	this->output_infos[n] = info;
}

moDataStream *moModule::getInput(int n) {
	std::map<int, moDataStream**>::iterator it;
	it = this->input_map.find(n);
	if ( it == this->input_map.end() )
		return NULL;
	return *it->second;
}

moDataStream *moModule::getOutput(int n) {
	std::map<int, moDataStream**>::iterator it;
	it = this->output_map.find(n);
	if ( it == this->output_map.end() )
		return NULL;
	return *it->second;
}

void moModule::setOutputType(int n, const std::string& type) {
	moDataStream *stream = this->getOutput(n);
	moDataStreamInfo *info = this->getOutputInfos(n);
	if ( stream )
		stream->setFormat(type);
	if ( info )
		info->setType(type);
}

void moModule::setInputType(int n, const std::string& type) {
	moDataStream *stream = this->getInput(n);
	moDataStreamInfo *info = this->getInputInfos(n);
	if ( stream )
		stream->setFormat(type);
	if ( info )
		info->setType(type);
}

void moModule::setInput(moDataStream *stream, int n) {
	std::ostringstream oss;
	std::map<int, moDataStream**>::iterator it;
	moDataStream **input = NULL;
	moDataStreamInfo *info = NULL;

	// search if the index is mapped to an input storage
	it = this->input_map.find(n);
	if ( it == this->input_map.end() ) {
		this->setError("Invalid input index");
		return;
	}

	// deference this input storage
	input = it->second;
	if ( input == NULL ) {
		this->setError("Invalid input mapping");
		return;
	}

	// get stream info for this storage
	info = this->input_infos[n];

	if ( *input != NULL )
		(*input)->removeObserver(this);
	*input = stream;
	if ( stream != NULL ) {
		if ( !info->isStreamValid(stream) ) {
			oss << "Input " << n << " accepts <" << info->getType() << \
				"> but got <" << stream->getFormat() << ">";
			LOG(MO_ERROR, oss.str());
			this->setError(oss.str());
			*input = NULL;
			return;
		}
	}
	if ( *input != NULL )
		(*input)->addObserver(this);
}
