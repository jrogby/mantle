
#pragma once

#include <lo/lo.h>
#include <string>

namespace mantle {

class OSC {
 public:
  OSC(const std::string &ip, unsigned short port);
  virtual ~OSC();

  // Get the liblo address for sending messages
  lo_address getAddress() { return this->address; }

  // Send a bundle (use lo_send_bundle_from)
  void sendBundle(lo_bundle bundle);

 private:
  lo_address address;
  std::string ip;
  unsigned short port;
};

}  // namespace mantle
