
#include "BlobTrackerMunkresModule.h"
#include "../Log.h"

namespace mantle {

#define NORMALIZATION_FACTOR 10000.

MODULE_DECLARE(BlobTrackerMunkres, "native",
               "Assigns persistent blob_id values by optimally matching blobs between frames with the Munkres (Hungarian) algorithm. Takes "
               "a 'blob' list and outputs a 'trackedblob' list; more robust than BlobTrackerGreedy for many close touches.");
MODULE_CLASSIFY(BlobTrackerMunkres, "tracking", "cpu", "blobs");

BlobTrackerMunkresModule::BlobTrackerMunkresModule() : BlobTrackerBaseModule() { MODULE_INIT(); }

void BlobTrackerMunkresModule::trackBlobs() {
  int A[DIM2_FINGER], *row = nullptr;
  int n2s[DIM_FINGER];
  int id = 0, i = 0, j = 0;

  int sn = this->old_blobs->size();
  int nn = this->new_blobs->size();

  assert(sn < DIM_FINGER);
  assert(nn < DIM_FINGER);

  int sid[DIM_FINGER];
  // The munkres algorithm expects integers since it's doing some optimizations.
  // Hence, we need to convert our internal doubles to ints later on.
  int nx[DIM_FINGER];
  int ny[DIM_FINGER];
  int sx[DIM_FINGER];
  int sy[DIM_FINGER];

  for(i = 0; i < sn; i++) {
    sid[i] = (*this->old_blobs)[i]->properties["blob_id"]->asInteger();
    // Normalize and put them into the int (!) array
    sx[i] = (*this->old_blobs)[i]->properties["x"]->asDouble() * NORMALIZATION_FACTOR;
    sy[i] = (*this->old_blobs)[i]->properties["y"]->asDouble() * NORMALIZATION_FACTOR;
  }
  for(i = 0; i < nn; i++) {
    // Normalize and put them into the int (!) array
    nx[i] = (*this->new_blobs)[i]->properties["x"]->asDouble() * NORMALIZATION_FACTOR;
    ny[i] = (*this->new_blobs)[i]->properties["y"]->asDouble() * NORMALIZATION_FACTOR;
  }

  // Setup distance matrix for contact matching.
  // The algorithm uses the integer values.
  for(j = 0; j < sn; j++) {
    row = A + nn * j;
    for(i = 0; i < nn; i++) { row[i] = dist2(nx[i] - sx[j], ny[i] - sy[j]); }
  }

  mtdev_match(n2s, A, nn, sn);

  for(i = 0; i < nn; i++) {
    j = n2s[i];
    id = j >= 0 ? sid[j] : -10;
    if(id == -10)
      // Atomically increment counter in case we got more than one tracker
      id = ++BlobTrackerBaseModule::id_counter;
    // No need to undo the normalization since we never changed the actual blob.
    (*this->new_blobs)[i]->properties["blob_id"]->set(id);
  }
}

}  // namespace mantle
