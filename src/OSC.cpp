
#include "OSC.h"
#include "Log.h"

namespace mantle {

LOG_DECLARE("OSC");

OSC::OSC(const std::string &ip, unsigned short port) {
  this->ip = ip;
  this->port = port;

  // Create liblo address
  char port_str[16];
  snprintf(port_str, sizeof(port_str), "%u", port);
  this->address = lo_address_new(ip.c_str(), port_str);

  if(!this->address) { LOG(MANTLE_ERROR, "unable to create OSC address for " << ip << ":" << port); }
}

OSC::~OSC() {
  if(this->address) { lo_address_free(this->address); }
}

void OSC::sendBundle(lo_bundle bundle) {
  if(!this->address || !bundle) {
    LOG(MANTLE_ERROR, "invalid address or bundle");
    return;
  }

  int ret = lo_send_bundle(this->address, bundle);
  if(ret == -1) { LOG(MANTLE_ERROR, "error sending OSC bundle: " << lo_address_errstr(this->address)); }
}

}  // namespace mantle
