
// check reactivision
// check http://www.openframeworks.cc/forum/viewtopic.php?t=486&highlight=fiducial
#include <stdlib.h>
#include <assert.h>
#include "FiducialFinderModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

#include "libfidtrack/segment.h"
#include "libfidtrack/fidtrackX.h"

namespace mantle {

MODULE_DECLARE(
    FiducialFinder, "native",
    "Detects reacTIVision 'amoeba' fiducial markers and outputs their id, position and angle. Expects a 1-channel binary image (errors "
    "otherwise, e.g. after Threshold); the image output shows annotated markers. Connect the data output to a tracker and Tuio.");
MODULE_CLASSIFY(FiducialFinder, "detection", "cpu", "fiducials");

typedef struct {
  Segmenter segmenter;
  FiducialX fiducials[MAX_FIDUCIALS];
  RegionX regions[MAX_FIDUCIALS * 4];
  TreeIdMap treeidmap;
  FidtrackerX fidtrackerx;
  ShortPoint *dmap;
} fiducials_data_t;

FiducialFinderModule::FiducialFinderModule() : ImageFilterModule() {
  MODULE_INIT();

  this->output_data = new DataStream("blob");
  this->declareOutput(1, &this->output_data,
                      new DataStreamInfo("data", "blob", "List of fiducials: fiducial_id, x, y (0..1), angle (rad)"));

  this->internal = malloc(sizeof(fiducials_data_t));

  // change input type
  this->setInputType(0, "cv::Mat");
}

FiducialFinderModule::~FiducialFinderModule() {
  this->clearFiducials();
  for(auto *item : this->published) delete item;
}

void FiducialFinderModule::clearFiducials() {
  DataGenericList::iterator it;
  for(it = this->fiducials.begin(); it != this->fiducials.end(); it++) delete (*it);
  this->fiducials.clear();
}

void FiducialFinderModule::allocateBuffers() {
  cv::Mat *src = static_cast<cv::Mat *>(this->input->getData());
  this->output_buffer = new cv::Mat(src->size(), CV_8UC3);
  LOG(MANTLE_DEBUG, "allocated output buffer for FiducialFinder module.");

  // first time, initialize fids
  fiducials_data_t *fids = (fiducials_data_t *)this->internal;
  initialize_treeidmap(&fids->treeidmap);

  fids->dmap = new ShortPoint[src->rows * src->cols];
  for(int y = 0; y < src->rows; y++) {
    for(int x = 0; x < src->cols; x++) {
      fids->dmap[y * src->cols + x].x = x;
      fids->dmap[y * src->cols + x].y = y;
    }
  }

  initialize_fidtrackerX(&fids->fidtrackerx, &fids->treeidmap, fids->dmap);
  initialize_segmenter(&fids->segmenter, src->cols, src->rows, fids->treeidmap.max_adjacencies);
}

void FiducialFinderModule::applyFilter(cv::Mat &image) {
  fiducials_data_t *fids = static_cast<fiducials_data_t *>(this->internal);
  DataGenericContainer *fiducial = nullptr;
  FiducialX *fdx = nullptr;
  int fid_count = 0, valid_fiducials = 0;
  bool do_image = this->output->getObserverCount() > 0 ? true : false;
  cv::Size size = image.size();

  assert(fids != nullptr);
  assert(!image.empty());

  if(image.channels() != 1) {
    this->setError("FiducialFinder input image must be a single channel binary image.");
    this->stop();
    return;
  }

  // prepare image if we have listener on output
  if(do_image) this->output_buffer->setTo(cv::Scalar(0, 0, 0));

  // libfidtrack
  step_segmenter(&fids->segmenter, (const unsigned char *)image.data);
  fid_count = find_fiducialsX(fids->fiducials, MAX_FIDUCIALS, &fids->fidtrackerx, &fids->segmenter, image.cols, image.rows);

  // prepare to refill fiducials
  this->clearFiducials();

  for(int i = 0; i < fid_count; i++) {
    fdx = &fids->fiducials[i];

    // invalid id (INVALID_FIDUCIAL_ID)
    if(fdx->id < 0) continue;

    // got a valid fiducial ! process...
    valid_fiducials++;

    LOGM(MANTLE_DEBUG, "fid:" << i << " id=" << fdx->id << " pos=" << fdx->x << "," << fdx->y << " angle=" << fdx->angle);

    fiducial = new DataGenericContainer();
    fiducial->properties["implements"] = new Property("fiducial,pos,tracked");
    fiducial->properties["fiducial_id"] = new Property(fdx->id);
    fiducial->properties["blob_id"] = new Property(fdx->id);
    fiducial->properties["x"] = new Property(fdx->x / static_cast<float>(size.width));
    fiducial->properties["y"] = new Property(fdx->y / static_cast<float>(size.height));
    fiducial->properties["angle"] = new Property(fdx->angle);
    fiducial->properties["leaf_size"] = new Property(fdx->leaf_size);
    fiducial->properties["root_size"] = new Property(fdx->root_size);
    this->fiducials.push_back(fiducial);

    // draw on output image
    if(do_image) {
      std::ostringstream oss;
      oss << fdx->id;
      cv::putText(*this->output_buffer, oss.str(), cv::Point(fdx->x, fdx->y - 20), cv::FONT_HERSHEY_DUPLEX, 1.0, cv::Scalar(20, 255, 20),
                  2);

      oss.str("");
      oss << "angle:" << int(Utils::radToDeg(fdx->angle));
      cv::putText(*this->output_buffer, oss.str(), cv::Point(fdx->x - 30, fdx->y), cv::FONT_HERSHEY_PLAIN, 1.0, cv::Scalar(20, 255, 20), 1);

      oss.str("");
      oss << "l/r:" << fdx->leaf_size << "/" << fdx->root_size;
      cv::putText(*this->output_buffer, oss.str(), cv::Point(fdx->x - 50, fdx->y + 20), cv::FONT_HERSHEY_PLAIN, 1.0,
                  cv::Scalar(20, 255, 20), 1);
    }
  }

  LOGM(MANTLE_DEBUG, "-> Found " << valid_fiducials << " fiducials");
  this->output_data->pushList(this->published, this->fiducials);
}

}  // namespace mantle
