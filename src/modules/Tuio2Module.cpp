/*
 * TUIO 2 Module
 *
 * Specifications : http://tuio.org/?tuio20
 *
 * Currently implemented : FRM, ALV, PTR, ALA, COA, TOK, BND(for PTR)
 *
 * Todo : LIA, SYM, T3D, P3D, B3D
 * + support multiple input (sync frame problem)
 * + check implements
 *
 *
 * Needed from the previous module:
 * - blob_id (from tracked implements)
 * - parent_node_id (from node implements)
 * - x (from pos implements)
 * - y (from pos implements)
 */

#include <sstream>
#include <list>
#include <assert.h>
#include <lo/lo.h>

#include "Tuio2Module.h"
#include "../Log.h"
#include "../DataGenericContainer.h"
#include "../DataStream.h"
#include "../OSC.h"
#include "../Utils.h"

namespace mantle {

MODULE_DECLARE(Tuio2, "native",
               "Sends tracked blobs as TUIO 2.0 messages over OSC/UDP to ip:port (pointers, tokens, bounds and hand/finger relations). "
               "Expects a 'trackedblob' list from a tracker.");
MODULE_CLASSIFY(Tuio2, "output", "cpu", "blobs, fiducials, hands");

enum {
  TUIO2_UNKNOWN = 0,
  TUIO2_CURSOR,
  TUIO2_FIDUCIAL,
};

Tuio2Module::Tuio2Module() : Module(MANTLE_MODULE_INPUT) {
  MODULE_INIT();

  this->input = nullptr;
  this->osc = nullptr;
  this->frame = 0;

  // declare properties
  this->properties["ip"] = new Property("127.0.0.1", "Destination IP address of the TUIO 2 client");
  this->properties["port"] = new Property(3333, "Destination UDP port (TUIO default 3333)");

  // declare input
  this->declareInput(0, &this->input, new DataStreamInfo("data", "trackedblob", "List of tracked blobs (blob_id, x, y 0..1)"));
}

Tuio2Module::~Tuio2Module() {
  if(this->osc != nullptr) delete this->osc;
}

void Tuio2Module::start() {
  this->osc = new OSC(this->property("ip").asString(), this->property("port").asInteger());
  Module::start();
}

void Tuio2Module::stop() {
  Module::stop();
  delete this->osc;
  this->osc = nullptr;
}

void Tuio2Module::notifyData(DataStream *input) {
  DataGenericList::iterator it;
  DataGenericList *list = nullptr;
  std::string implements;
  int format = 0;
  bool ret = false, have_relation = false;
  std::list<int> ids_parent, ids_blob;
  std::list<int>::iterator it_parent, it_blob;
  std::map<int, int> map_node_blob;
  int id_blob = 0, id_parent = 0;

  assert(input != nullptr);
  assert(input == this->input);

  // lock input to ensure data will be not be modified
  this->input->lock();

  // create OSC bundle using liblo
  lo_bundle bundle = lo_bundle_new(LO_TT_IMMEDIATE);

  // append frame message
  lo_message frm_msg = lo_message_new();
  lo_message_add_int32(frm_msg, this->frame++);
  lo_message_add_int32(frm_msg, (int)Utils::time());
  lo_message_add_string(frm_msg, "mantle");  // FIXME add a config.h, and use this value
  lo_bundle_add_message(bundle, "/tuio2/frm", frm_msg);

  // append alive blob/object/...
  lo_message alv_msg = lo_message_new();
  list = (DataGenericList *)this->input->getData();
  for(it = list->begin(); it != list->end(); it++) {
    implements = (*it)->properties["implements"]->asString();

    // ensure the item is tracked
    if(!Utils::inList("tracked", implements)) {
      // FIXME launch error, we have received a item without tracked implementation !
      continue;
    }

    // item is tracked, we can safely use blob_id
    id_blob = (*it)->properties["blob_id"]->asInteger();
    lo_message_add_int32(alv_msg, id_blob);

    // use this loop to determine if we must send link relation

    // item have tree information, use it !
    if(Utils::inList("node", implements)) {
      map_node_blob[(*it)->properties["node_id"]->asInteger()] = id_blob;
      // since parent_node_id is not mandatory, check first.
      if((*it)->hasProperty("parent_node_id")) {
        have_relation = true;
        ids_blob.push_back(id_blob);
        ids_parent.push_back((*it)->properties["parent_node_id"]->asInteger());
      }
    }
  }
  lo_bundle_add_message(bundle, "/tuio2/alv", alv_msg);

  // pack every item into the bundle
  // (format have already been checked at setInput()
  format = this->probe();
  if(format == TUIO2_FIDUCIAL)
    ret = this->packFiducial(bundle);
  else if(format == TUIO2_CURSOR)
    ret = this->packBlob(bundle);

  // if relation have been found between blob, just add them
  if(have_relation == true) {
    // ensure parent / blob are not duplicate
    ids_parent.unique();
    ids_blob.unique();

    // send alive message only for item who have relation
    lo_message ala_msg = lo_message_new();
    for(it_parent = ids_parent.begin(); it_parent != ids_parent.end(); it_parent++)
      lo_message_add_int32(ala_msg, map_node_blob[*it_parent]);
    for(it_blob = ids_blob.begin(); it_blob != ids_blob.end(); it_blob++) lo_message_add_int32(ala_msg, *it_blob);
    lo_bundle_add_message(bundle, "/tuio2/ala", ala_msg);

    // now send relation with coa message
    for(it_parent = ids_parent.begin(); it_parent != ids_parent.end(); it_parent++) {
      id_parent = map_node_blob[*it_parent];

      // create the coa message, and add the parent blob_id
      lo_message coa_msg = lo_message_new();
      lo_message_add_int32(coa_msg, id_parent);
      lo_message_add_int32(coa_msg, 0);  // FIXME slot

      // now add all children of this current parent
      for(it = list->begin(); it != list->end(); it++) {
        implements = (*it)->properties["implements"]->asString();
        if(!Utils::inList("node", implements)) continue;
        if(!(*it)->hasProperty("parent_node_id")) continue;
        id_parent = (*it)->properties["parent_node_id"]->asInteger();
        if(id_parent != *it_parent) continue;
        lo_message_add_int32(coa_msg, (*it)->properties["blob_id"]->asInteger());
      }

      lo_bundle_add_message(bundle, "/tuio2/coa", coa_msg);
    }
  }

  // unlock input before sending (no more input usage)
  this->input->unlock();

  // send only if packing is done correctly
  if(ret) this->osc->sendBundle(bundle);

  lo_bundle_free_messages(bundle);
}

bool Tuio2Module::packBlob(lo_bundle bundle) {
  DataGenericList::iterator it;
  DataGenericList *list = nullptr;

  list = (DataGenericList *)this->input->getData();
  for(it = list->begin(); it != list->end(); it++) {
    // format is /tuio2/ptr s_id tu_id c_id x_pos y_pos width press [x_vel y_vel m_acc]
    lo_message ptr_msg = lo_message_new();
    lo_message_add_int32(ptr_msg, (*it)->properties["blob_id"]->asInteger());  // s_id
    lo_message_add_int32(ptr_msg, 1);                                          // tu_id (default right index)
    lo_message_add_int32(ptr_msg, (*it)->properties["blob_id"]->asInteger());  // c_id
    lo_message_add_float(ptr_msg, (float)(*it)->properties["x"]->asDouble());  // x_pos
    lo_message_add_float(ptr_msg, (float)(*it)->properties["y"]->asDouble());  // y_pos
    lo_message_add_int32(ptr_msg, 0);                                          // width
    lo_message_add_int32(ptr_msg, 1);                                          // press (1=pressed)
    lo_bundle_add_message(bundle, "/tuio2/ptr", ptr_msg);

    if(Utils::inList("size", (*it)->properties["implements"]->asString())) {
      lo_message bnd_msg = lo_message_new();
      lo_message_add_int32(bnd_msg, (*it)->properties["blob_id"]->asInteger());       // s_id
      lo_message_add_float(bnd_msg, (float)(*it)->properties["x"]->asDouble());       // x_pos
      lo_message_add_float(bnd_msg, (float)(*it)->properties["y"]->asDouble());       // y_pos
      lo_message_add_float(bnd_msg, 0.f);                                             // angle
      lo_message_add_float(bnd_msg, (float)(*it)->properties["width"]->asDouble());   // width
      lo_message_add_float(bnd_msg, (float)(*it)->properties["height"]->asDouble());  // height
      lo_message_add_float(bnd_msg, 1.0f);                                            // area (FIXME)
      lo_bundle_add_message(bundle, "/tuio2/bnd", bnd_msg);
    }
  }

  return true;
}
bool Tuio2Module::packFiducial(lo_bundle bundle) {
  DataGenericList::iterator it;
  DataGenericList *list = nullptr;

  list = (DataGenericList *)this->input->getData();
  for(it = list->begin(); it != list->end(); it++) {
    // format is /tuio2/tok s_id tu_id c_id x_pos y_pos angle [x_vel y_vel a_vel m_acc r_acc]
    lo_message tok_msg = lo_message_new();
    lo_message_add_int32(tok_msg, (*it)->properties["blob_id"]->asInteger());      // s_id
    lo_message_add_int32(tok_msg, (*it)->properties["blob_id"]->asInteger());      // tu_id
    lo_message_add_int32(tok_msg, (*it)->properties["blob_id"]->asInteger());      // c_id
    lo_message_add_float(tok_msg, (float)(*it)->properties["x"]->asDouble());      // x_pos
    lo_message_add_float(tok_msg, (float)(*it)->properties["y"]->asDouble());      // y_pos
    lo_message_add_float(tok_msg, (float)(*it)->properties["angle"]->asDouble());  // angle
    lo_bundle_add_message(bundle, "/tuio2/tok", tok_msg);
  }

  return true;
}

int Tuio2Module::probe() {
  DataGenericList::iterator it;
  DataGenericList *list = nullptr;

  list = (DataGenericList *)this->input->getData();
  it = list->begin();
  if(it == list->end()) return TUIO2_UNKNOWN;
  if(Utils::inList("fiducial", (*it)->properties["implements"]->asString())) return TUIO2_FIDUCIAL;
  return TUIO2_CURSOR;
}

void Tuio2Module::update() {}

}  // namespace mantle
