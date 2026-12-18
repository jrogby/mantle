
#include "BlobTrackerBaseModule.h"
#include "../Log.h"
#include "../Utils.h"

namespace mantle {

MODULE_DECLARE(BlobTrackerBase, "native",
               "Base class for blob trackers (not meant to be used directly). Takes a 'blob' list, assigns persistent blob_id values "
               "across frames and outputs a 'trackedblob' list; use BlobTrackerGreedy or BlobTrackerMunkres instead.");
MODULE_CLASSIFY(BlobTrackerBase, "tracking", "cpu", "blobs");

std::atomic<int> BlobTrackerBaseModule::id_counter{0};

BlobTrackerBaseModule::BlobTrackerBaseModule() : Module(MANTLE_MODULE_INPUT | MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();

  // initialize input/output
  this->input = nullptr;
  this->output = new DataStream("trackedblob");

  // declare input/output
  this->declareInput(0, &this->input, new DataStreamInfo("data", "blob", "List of untracked blobs (x, y normalized 0..1)"));
  this->declareOutput(0, &this->output, new DataStreamInfo("data", "trackedblob", "List of tracked blobs with persistent blob_id"));

  this->properties["max_age"] = new Property(10, "Frames a lost blob is kept alive before it is dropped");
  this->properties["min_age"] = new Property(3, "Frames a new blob must persist before it is output");
  // The maximum amount of degrees a blob may be rotated before we consider
  // the rotation having gone to the next quadrant.
  this->properties["max_rotation_speed"] = new Property(46, "Max angle change per frame (deg) before a flip is assumed");

  this->new_blobs = new DataGenericList();
  this->old_blobs = new DataGenericList();
  this->adolescent = new DataGenericList();
}

BlobTrackerBaseModule::~BlobTrackerBaseModule() { delete this->output; }

void BlobTrackerBaseModule::trackBlobs() {
  // For every blob in this->new_blobs, find the corresponding blob
  // from the last frame in this->old_blobs and assign it the same
  // ID. If no such blob exists, make it a new blob and give it a new ID.
}

void BlobTrackerBaseModule::trackAngles() {
  // For every blob in this->new_blobs, if that blob has a volatile angle,
  // we need to keep track of the rotation on the tracking level.
  // A blob has a volatile angle if we only get the blob's bounding box'
  // angle, which is always [0..90) and when you get to 90, it restarts at 0.
  // We reconstruct the real angle [0..360) from that by counting how often
  // the bounding box has "fallen over", i.e. how often there were severe jumps
  // with respect to the angle that were > max_rotation_speed, which we consider
  // as 'rotating from one quadrant to the next'. Camera FPS isn't unlimited...
  DataGenericList::iterator it, oit;
  std::string implements;
  int angle = 0, last_angle = 0, diff = 0, trackedangle = 0, fallen_over = 0, oid = 0, id = 0;
  int max_diff = this->property("max_rotation_speed").asDouble();
  bool in = false;

  for(it = this->new_blobs->begin(); it != this->new_blobs->end(); it++) {
    implements.clear();
    implements = (*it)->properties["implements"]->asString();
    if(!Utils::inList("volatileangle", implements)) continue;

    angle = Utils::radToDeg((*it)->properties["angle"]->asDouble());

    id = (*it)->properties["blob_id"]->asInteger();
    in = false;
    for(oit = this->old_blobs->begin(); oit != this->old_blobs->end(); oit++) {
      oid = (*oit)->properties["blob_id"]->asInteger();
      if(oid == id) {
        in = true;
        break;
      }
    }
    //if (!(*it)->hasProperty("last_angle")) {
    if(!in) {
      // First time we want to track this blob's angle.
      (*it)->properties["last_angle"] = new Property(angle);
      (*it)->properties["fallen_over"] = new Property(0);
      continue;
    }
    fallen_over = (*oit)->properties["fallen_over"]->asInteger();
    last_angle = (*oit)->properties["last_angle"]->asInteger();

    diff = last_angle - angle;
    if(fabs((float)diff) > max_diff) {
      if(last_angle > angle)
        fallen_over++;
      else
        fallen_over--;
    }
    // %360+360 because otherwise it will not work for negative numbers,
    // different from e.g. python: >>> -23 % 360 == 337, but in cpp: -23
    trackedangle = ((angle + 90 * fallen_over) % 360 + 360) % 360;
    (*it)->properties["fallen_over"] = new Property(fallen_over);
    (*it)->properties["last_angle"] = new Property(angle);
    (*it)->properties["angle"]->set(Utils::degToRad(trackedangle));
  }
}

void BlobTrackerBaseModule::update() {
  DataGenericList::iterator it, oit;
  DataGenericList* blobs = nullptr;
  std::string implements;
  int max_age = this->property("max_age").asInteger();
  int min_age = this->property("min_age").asInteger();
  int age = 0;

  // Clear new blob assignments from the last frame
  this->new_blobs->clear();
  this->adolescent->clear();

  for(it = this->old_blobs->begin(); it != this->old_blobs->end(); it++)
    (*it)->properties["age"]->set((*it)->properties["age"]->asInteger() + 1);

  // Copy the new blobs to our new_blobs list,
  // afterwards we'll assign ID's
  blobs = static_cast<DataGenericList*>(this->input->getData());
  this->input->lock();
  for(it = blobs->begin(); it != blobs->end(); it++) {
    DataGenericContainer* blob = (*it)->clone();
    implements = blob->properties["implements"]->asString();
    // Indicate that the blob has been tracked, i.e. blob_id exists.
    implements += ",tracked";
    blob->properties["implements"]->set(implements);
    blob->properties["blob_id"] = new Property(0);
    blob->properties["age"] = new Property(0);
    this->new_blobs->push_back(blob);
  }
  this->input->unlock();

  // Try to find the blobs from the last $max_age frames in the new
  // frame and assign IDs accordingly.
  this->trackBlobs();

  // In case there are blobs with the flag 'volatileangle', the finder wants us
  // to track the angle of the blob.
  this->trackAngles();

  bool in = false;
  int oid = 0, id = 0;
  for(oit = this->old_blobs->begin(); oit != this->old_blobs->end(); oit++) {
    in = false;
    oid = (*oit)->properties["blob_id"]->asInteger();
    for(it = this->new_blobs->begin(); it != this->new_blobs->end(); it++) {
      id = (*it)->properties["blob_id"]->asInteger();
      if(oid == id) {
        in = true;
        break;
      }
    }
    // If a blob got lost, but not for too long, assume it's still there,
    // as long as it *was* there for some time already
    age = (*oit)->properties["age"]->asInteger();
    if(!in) {
      if((age <= max_age) && (age >= min_age)) this->new_blobs->push_back(*oit);
    } else
      (*it)->properties["age"]->set((min_age <= age) && (age <= max_age) ? min_age : age);
  }

  // Find all the blobs that are old enough
  for(it = this->new_blobs->begin(); it != this->new_blobs->end(); it++) {
    age = (*it)->properties["age"]->asInteger();
    if((age <= max_age) && (age >= min_age)) this->adolescent->push_back(*it);
  }

  // Send those blobs (possibly empty) down the pipeline
  this->output->push(this->adolescent);

  // Make the new list the old list for the next frame
  DataGenericList* tmp = this->old_blobs;
  this->old_blobs = this->new_blobs;
  this->new_blobs = tmp;
}

void BlobTrackerBaseModule::notifyData(DataStream* input) {
  assert(input != nullptr);
  assert(input == this->input);
  this->notifyUpdate();
}

}  // namespace mantle
