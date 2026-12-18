
#include "BlobTrackerGreedyModule.h"

#include <math.h>
#include "../Log.h"
#include "../Utils.h"

namespace mantle {

MODULE_DECLARE(BlobTrackerGreedy, "native",
               "Assigns persistent blob_id values by matching each new blob to the nearest blob from the previous frame (within "
               "max_distance). Takes a 'blob' list (e.g. from BlobFinder) and outputs a 'trackedblob' list for BlobCalibration or Tuio.");
MODULE_CLASSIFY(BlobTrackerGreedy, "tracking", "cpu", "blobs");

BlobTrackerGreedyModule::BlobTrackerGreedyModule() : BlobTrackerBaseModule() {
  MODULE_INIT();

  this->properties["max_distance"] = new Property(0.1, "Max distance (0..1 normalized) to match a blob to a previous one");
}

void BlobTrackerGreedyModule::trackBlobs() {
  DataGenericList::iterator it, it_old;
  double distance = NAN, min_distance = NAN, old_x = NAN, old_y = NAN, new_x = NAN, new_y = NAN;
  int old_fid = 0, fid = 0, old_id = 0;
  DataGenericContainer* closest_blob = nullptr;
  std::string implements, old_implements;
  bool old_is_fid = false, new_is_fid = false, new_is_volatile = false;
  int max_age = this->property("max_age").asInteger();
  this->reused.clear();

  for(it = this->new_blobs->begin(); it != this->new_blobs->end(); it++) {
    // For each blob from the new frame, find the closest one from the old frame(s)
    closest_blob = nullptr;
    min_distance = this->properties["max_distance"]->asDouble();

    new_x = (*it)->properties["x"]->asDouble();
    new_y = (*it)->properties["y"]->asDouble();
    implements = (*it)->properties["implements"]->asString();
    new_is_fid = Utils::inList("fiducial", implements) || Utils::inList("markerlessobject", implements);
    new_is_volatile = Utils::inList("volatile", implements);

    for(it_old = this->old_blobs->begin(); it_old != this->old_blobs->end(); it_old++) {
      old_id = (*it_old)->properties["blob_id"]->asInteger();
      if(std::count(this->reused.begin(), this->reused.end(), old_id))
        // Blob was already assigned, i.e. the ID was already reused.
        continue;

      old_implements = (*it_old)->properties["implements"]->asString();
      old_is_fid = Utils::inList("fiducial", old_implements) || Utils::inList("markerlessobject", old_implements);
      if(old_is_fid && new_is_fid && !new_is_volatile) {
        // We got two perfectly matched objects/fiducials.
        fid = (*it)->properties["fiducial_id"]->asInteger();
        old_fid = (*it_old)->properties["fiducial_id"]->asInteger();
        if(fid != old_fid)
          // This just can't be the same blob if it got a different fiducial ID.
          continue;
      }

      if(!old_is_fid && new_is_fid)
        // If the old blob wasn't a fiducial but the new one is, there can't be a match.
        continue;

      // FIXME Make sure that our INPUT is in 0.0 - 1.0. I checked and it seemed to not always be...
      old_x = (*it_old)->properties["x"]->asDouble();
      old_y = (*it_old)->properties["y"]->asDouble();
      distance = sqrt(pow(old_x - new_x, 2) + pow(old_y - new_y, 2));

      if(distance < min_distance) {
        closest_blob = (*it_old);
        min_distance = distance;
      }
    }

    //found the closest one out of teh ones that are left, assign id, and invalidate old blob
    if(closest_blob) {
      old_id = closest_blob->properties["blob_id"]->asInteger();
      (*it)->properties["blob_id"]->set(old_id);

      old_implements = closest_blob->properties["implements"]->asString();
      old_is_fid = Utils::inList("fiducial", old_implements) || Utils::inList("markerlessobject", old_implements);
      if(old_is_fid && new_is_fid && new_is_volatile) {
        // If the new blob is volatile and we have an old blob that is an object/fiducial,
        // detection may very well just have failed.
        // We just copy over the fiducial info from the old blob and assume
        // it didn't change. (Which, in *most* cases, should be a safe assumption.)
        old_fid = closest_blob->properties["fiducial_id"]->asInteger();
        (*it)->properties["fiducial_id"]->set(old_fid);
      }

      // Indicate that we reused this blob already and that it shouldn't be considered anymore
      this->reused.push_back(old_id);
    }
    //this must be a new blob, so assign new ID
    else
      // Atomically increment counter in case we got more than one tracker
      (*it)->properties["blob_id"]->set(++BlobTrackerBaseModule::id_counter);
  }
  for(it = this->new_blobs->begin(); it != this->new_blobs->end(); it++) {
    // Make all volatile fiducials/objects forcefully expire if they weren't retained.
    implements = (*it)->properties["implements"]->asString();
    new_is_volatile = Utils::inList("volatile", implements);
    if(new_is_volatile && (*it)->properties["fiducial_id"]->asInteger() == -1) (*it)->properties["age"]->set(max_age + 1);
  }
}

}  // namespace mantle
