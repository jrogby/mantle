
#include "../Log.h"
#include "../Module.h"
#include "../DataGenericContainer.h"
#include "../DataStream.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers
#include "BlobJustifyModule.h"

namespace mantle {

MODULE_DECLARE(BlobJustify, "native",
               "Applies a linear transform to blob positions: X = ma*x + mb*y + dx, Y = mc*x + md*y + dy. Use it to shift, scale, rotate "
               "or flip blob coordinates.");
MODULE_CLASSIFY(BlobJustify, "tracking", "cpu", "blobs");

BlobJustifyModule::BlobJustifyModule() : Module(MANTLE_MODULE_INPUT | MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();

  this->properties["dx"] = new Property(0.0, "Offset added to the transformed X coordinate");
  this->properties["dy"] = new Property(0.0, "Offset added to the transformed Y coordinate");
  this->properties["ma"] = new Property(1.0, "Matrix coefficient: x contribution to X");
  this->properties["mb"] = new Property(0.0, "Matrix coefficient: y contribution to X");
  this->properties["mc"] = new Property(0.0, "Matrix coefficient: x contribution to Y");
  this->properties["md"] = new Property(1.0, "Matrix coefficient: y contribution to Y");

  this->input = nullptr;
  this->declareInput(0, &this->input, new DataStreamInfo("data", "blob", "List of blobs (x, y 0..1)"));

  this->output = new DataStream("blob");
  this->declareOutput(0, &this->output, new DataStreamInfo("data", "blob", "List of blobs with transformed x, y"));
}

BlobJustifyModule::~BlobJustifyModule() {
  delete this->output;
  this->clearBlobs();
}

void BlobJustifyModule::clearBlobs() {
  for(DataGenericContainer *blob : this->blobs) delete blob;
  this->blobs.clear();
}

void BlobJustifyModule::notifyData(DataStream *input) {
  double ma = this->property("ma").asDouble(), mb = this->property("mb").asDouble();
  double mc = this->property("mc").asDouble(), md = this->property("md").asDouble();
  double dx = this->property("dx").asDouble(), dy = this->property("dy").asDouble();

  DataGenericList moved;
  input->lock();
  auto *list = static_cast<DataGenericList *>(input->getData());
  if(list != nullptr)
    for(DataGenericContainer *blob : *list) moved.push_back(blob->clone());
  input->unlock();
  for(DataGenericContainer *blob : moved) {
    double x = blob->properties["x"]->asDouble(), y = blob->properties["y"]->asDouble();
    blob->properties["x"]->set(ma * x + mb * y + dx);
    blob->properties["y"]->set(mc * x + md * y + dy);
  }

  this->output->lock();
  this->clearBlobs();
  this->blobs = moved;
  this->output->unlock();
  this->output->push(&this->blobs);
}

void BlobJustifyModule::update() {}

}  // namespace mantle
