

//
// Basic abstraction of thread/semaphore for WIN32 and Posix
//

#include "Thread.h"

#include "pasync.h"

namespace movid {

Thread::Thread(thread_process_t _process, void *_userdata) : pt::thread(false) {
	this->process = _process;
	this->userdata = _userdata;
	this->want_quit = false;
}


Thread::~Thread() {
}

void Thread::execute() {
	this->process(this);
}

void *Thread::getUserData() {
	return this->userdata;
}

void Thread::stop() {
	this->want_quit = true;
}

bool Thread::wantQuit() {
	return this->want_quit;
}

bool Thread::relax(int m) {
	return pt::thread::relax(m);
}

}  // namespace movid
