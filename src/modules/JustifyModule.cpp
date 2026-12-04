
#include <assert.h>
#include "../Log.h"
#include "../Module.h"
#include "../DataGenericContainer.h"
#include "../DataStream.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers
#include "JustifyModule.h"

namespace mantle {

MODULE_DECLARE(Justify, "native",
               "Applies a linear transform to blob positions: X = ma*x + mb*y + dx, Y = mc*x + md*y + dy. Use it to shift, scale, rotate "
               "or flip blob coordinates.");

JustifyModule::JustifyModule() : Module(MANTLE_MODULE_INPUT | MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();

  this->properties["dx"] = new Property(0.0, "Offset added to the transformed X coordinate");
  this->properties["dy"] = new Property(0.0, "Offset added to the transformed Y coordinate");
  this->properties["ma"] = new Property(1.0, "Matrix coefficient: x contribution to X");
  this->properties["mb"] = new Property(0.0, "Matrix coefficient: y contribution to X");
  this->properties["mc"] = new Property(0.0, "Matrix coefficient: x contribution to Y");
  this->properties["md"] = new Property(1.0, "Matrix coefficient: y contribution to Y");

  this->input = nullptr;
  this->declareInput(0, &this->input, new DataStreamInfo("data", "blob", "List of blobs (x, y 0..1)"));

  this->output = new DataStream("GenericTouch");
  this->declareOutput(0, &this->output, new DataStreamInfo("data", "blob", "List of blobs with transformed x, y"));
}

JustifyModule::~JustifyModule() {
  if(this->output != nullptr) delete this->output;
}

void JustifyModule::notifyData(DataStream *input) {
  assert(input != nullptr);
  assert(input == this->input);

  std::string format = input->getFormat();

  this->input->lock();
  DataGenericList::iterator it;
  for(it = this->blobs.begin(); it != this->blobs.end(); it++) delete (*it);
  this->blobs.clear();

  DataGenericList *list = (DataGenericList *)this->input->getData();
  for(it = list->begin(); it != list->end(); it++) {
    // FIXME !
    if(format == "GenericFiducial") {
      assert((*it)->properties["type"]->asString() == "fiducial");
    } else if(format == "GenericTouch") {
      assert((*it)->properties["type"]->asString() == "touch");
    }
    float x = (float)(*it)->properties["x"]->asDouble();
    float y = (float)(*it)->properties["y"]->asDouble();
    float ma = this->property("ma").asDouble();
    float mb = this->property("mb").asDouble();
    float mc = this->property("mc").asDouble();
    float md = this->property("md").asDouble();
    float dx = this->property("dx").asDouble();
    float dy = this->property("dy").asDouble();

    LOGM(MANTLE_INFO, "id=" << (*it)->properties["id"]->asInteger() << " x=" << x << " y=" << y);
    DataGenericContainer *touch = new DataGenericContainer();
    touch->properties["type"] = new Property((*it)->properties["type"]->asString());
    touch->properties["id"] = new Property((*it)->properties["id"]->asInteger());
    touch->properties["x"] = new Property(ma * x + mb * y + dx);
    touch->properties["y"] = new Property(mc * x + md * y + dy);
    if(format == "GenericFiducial") {
      touch->properties["angle"] = new Property((*it)->properties["angle"]->asDouble());
      touch->properties["leaf_size"] = new Property((*it)->properties["leaf_size"]->asDouble());
      touch->properties["root_size"] = new Property((*it)->properties["root_size"]->asDouble());
    }
    if(format == "GenericTouch") {
      touch->properties["w"] = new Property((*it)->properties["w"]->asDouble());
      touch->properties["h"] = new Property((*it)->properties["h"]->asDouble());
    }
    this->blobs.push_back(touch);
  }
  this->output->push(&this->blobs);

  this->input->unlock();
}

void JustifyModule::update() {
  if((this->input == nullptr) || (this->output == nullptr)) return;
}

}  // namespace mantle
