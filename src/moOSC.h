
#ifndef MO_OSC_H
#define MO_OSC_H

#include <lo/lo.h>
#include <string>

class moOSC {
public:
	moOSC(const std::string &ip, unsigned short port);
	virtual ~moOSC();

	// Get the liblo address for sending messages
	lo_address getAddress() { return this->address; }

	// Send a bundle (use lo_send_bundle_from)
	void sendBundle(lo_bundle bundle);

private:
	lo_address address;
	std::string ip;
	unsigned short port;
};

#endif

