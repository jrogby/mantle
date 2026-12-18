
//
// TUIO Module, supporting GenericTouch and GenericFiducial
//
// Specifications : http://tuio.org/?specification
//
// Currently implemented :
// 2D Interactive Surface
//
//  /tuio/2Dobj set s i x y a X Y A m r
//  /tuio/2Dcur set s x y X Y m
//
// Table 1: semantic types of set messages
// s 		Session ID (temporary object ID) 	int32
// i 		Class ID (e.g. marker ID) 			int32
// x, y, z 	Position 							float32, range 0...1
// a, b, c 	Angle 								float32, range 0..2PI
// w, h, d 	Dimension 							float32, range 0..1
// f, v 	Area, Volume 						float32, range 0..1
// X, Y ,Z 	Velocity vector (motion speed & direction) 	float32
// A, B, C 	Rotation velocity vector (rotation speed & direction) 	float32
// m 		Motion acceleration 				float32
// r 		Rotation acceleration 				float32
// P 		Free parameter 						type defined by OSC message header

#include <sstream>
#include <assert.h>
#include <lo/lo.h>

#include "TuioModule.h"
#include "../Log.h"
#include "../DataGenericContainer.h"
#include "../DataStream.h"
#include "../OSC.h"
#include "../Utils.h"

namespace mantle {

MODULE_DECLARE(Tuio, "native",
               "Sends tracked blobs as TUIO 1.1 messages over OSC/UDP to ip:port: /tuio/2Dcur for touches, /tuio/2Dobj for fiducials and "
               "objects. Expects a 'trackedblob' list from a tracker or BlobCalibration.");
MODULE_CLASSIFY(Tuio, "output", "cpu", "blobs, fiducials, hands");

enum {
  TUIO_UNKNOWN = 0,
  TUIO_2DCUR,
  TUIO_2DOBJ,
};

TuioModule::TuioModule() : Module(MANTLE_MODULE_INPUT) {
  MODULE_INIT();

  this->input = nullptr;
  this->osc = nullptr;
  this->fseq = 0;
  this->type = TUIO_UNKNOWN;

  // declare inputs
  this->declareInput(0, &this->input, new DataStreamInfo("data", "trackedblob", "List of tracked blobs (blob_id, x, y 0..1)"));

  // declare properties
  this->properties["ip"] = new Property("127.0.0.1", "Destination IP address of the TUIO client");
  this->properties["port"] = new Property(3333, "Destination UDP port (TUIO default 3333)");
  this->properties["sendsize"] = new Property(true, "Append blob width and height to 2Dcur messages");
}

TuioModule::~TuioModule() {
  if(this->osc != nullptr) delete this->osc;
}

void TuioModule::start() {
  this->osc = new OSC(this->property("ip").asString(), this->property("port").asInteger());
  Module::start();
}

void TuioModule::stop() {
  Module::stop();
  delete this->osc;
  this->osc = nullptr;
}

void TuioModule::notifyData(DataStream *input) {
  DataGenericList::iterator it;
  DataGenericList *list = nullptr;

  assert(input != nullptr);
  assert(input == this->input);

  // out input have been updated !
  LOGM(MANTLE_TRACE, "Updating Tuio stream");
  this->input->lock();

  list = static_cast<DataGenericList *>(this->input->getData());

  // we must have data to probe the first time which data we got
  // and extract if it will be fiducial or simple blob
  if(this->type == TUIO_UNKNOWN) {
    it = list->begin();
    if(it == list->end()) {
      this->input->unlock();
      return;
    }

    std::string implements = (*it)->properties["implements"]->asString();
    if(Utils::inList("fiducial", implements) || Utils::inList("markerlessobject", implements))
      this->type = TUIO_2DOBJ;
    else
      this->type = TUIO_2DCUR;
  }

  std::string osc_path;
  if(this->type == TUIO_2DOBJ)
    osc_path = "/tuio/2Dobj";
  else
    osc_path = "/tuio/2Dcur";

  // Create bundle using liblo
  lo_bundle bundle = lo_bundle_new(LO_TT_IMMEDIATE);
  lo_address addr = this->osc->getAddress();

  //
  // Alive message
  //

  lo_message alive_msg = lo_message_new();
  lo_message_add_string(alive_msg, "alive");

  for(it = list->begin(); it != list->end(); it++) {
    assert(Utils::inList("tracked", (*it)->properties["implements"]->asString()));
    assert(Utils::inList("pos", (*it)->properties["implements"]->asString()));
    lo_message_add_int32(alive_msg, (*it)->properties["blob_id"]->asInteger());
  }

  lo_bundle_add_message(bundle, osc_path.c_str(), alive_msg);

  //
  // Set message
  //

  for(it = list->begin(); it != list->end(); it++) {
    lo_message set_msg = lo_message_new();
    lo_message_add_string(set_msg, "set");

    if(this->type == TUIO_2DOBJ) {
      // /tuio/2Dobj set s i x y a X Y A m r
      lo_message_add_int32(set_msg, (*it)->properties["blob_id"]->asInteger());      // session id
      lo_message_add_int32(set_msg, (*it)->properties["fiducial_id"]->asInteger());  // class id
      lo_message_add_float(set_msg, (float)(*it)->properties["x"]->asDouble());      // x
      lo_message_add_float(set_msg, (float)(*it)->properties["y"]->asDouble());      // y
      lo_message_add_float(set_msg, (float)(*it)->properties["angle"]->asDouble());  // a
      lo_message_add_float(set_msg, 0.f);                                            // X
      lo_message_add_float(set_msg, 0.f);                                            // Y
      lo_message_add_float(set_msg, 0.f);                                            // A
      lo_message_add_float(set_msg, 0.f);                                            // m
      lo_message_add_float(set_msg, 0.f);                                            // r
    } else if(this->type == TUIO_2DCUR) {
      // /tuio/2Dcur set s x y X Y m
      lo_message_add_int32(set_msg, (*it)->properties["blob_id"]->asInteger());  // session id
      lo_message_add_float(set_msg, (float)(*it)->properties["x"]->asDouble());  // x
      lo_message_add_float(set_msg, (float)(*it)->properties["y"]->asDouble());  // y
      lo_message_add_float(set_msg, 0.f);                                        // X
      lo_message_add_float(set_msg, 0.f);                                        // Y
      lo_message_add_float(set_msg, 0.f);                                        // m
      if(this->property("sendsize").asBool() && Utils::inList("size", (*it)->properties["implements"]->asString())) {
        lo_message_add_float(set_msg, (float)(*it)->properties["width"]->asDouble());   // w
        lo_message_add_float(set_msg, (float)(*it)->properties["height"]->asDouble());  // h
      }
    }
    lo_bundle_add_message(bundle, osc_path.c_str(), set_msg);
  }

  //
  // Frame sequence message
  //

  lo_message fseq_msg = lo_message_new();
  lo_message_add_string(fseq_msg, "fseq");
  lo_message_add_int32(fseq_msg, this->fseq++);
  lo_bundle_add_message(bundle, osc_path.c_str(), fseq_msg);

  LOGM(MANTLE_TRACE, "Sending OSC bundle");
  this->osc->sendBundle(bundle);

  lo_bundle_free_messages(bundle);

  this->input->unlock();
  LOGM(MANTLE_TRACE, "TUIO done");
}

void TuioModule::update() {}

}  // namespace mantle
