
#include <sstream>
#include <assert.h>

#include "OpenCVCompat.h"  // OpenCV 5.x headers

#include "ImageDisplayModule.h"
#include "../DataStream.h"
#include "../Log.h"
#include "WindowSize.h"

namespace mantle {

MODULE_DECLARE(ImageDisplay, "native",
               "Shows the incoming image in a native desktop window named by 'name', in the web GUI's Displays area, or both "
               "('target'). Accepts any image.");
MODULE_CLASSIFY(ImageDisplay, "output", "cpu", "");

static unsigned int _count = 0;
static int _open_windows = 0;

int imageDisplayWindowCount() { return _open_windows; }

static void closeDisplayWindow(const std::string &name) {
  cv::destroyWindow(name);
  if(--_open_windows <= 0) {
    _open_windows = 0;
    cv::waitKey(1);      // let Cocoa actually close the window
    setDockIcon(false);  // no windows left: leave the Dock
  }
}

ImageDisplayModule::ImageDisplayModule() : Module(MANTLE_MODULE_INPUT) {
  MODULE_INIT();

  this->input = nullptr;
  this->img = nullptr;

  // declare inputs
  this->declareInput(0, &this->input, new DataStreamInfo("image", "cv::Mat", "Any image to show in the window"));

  // declare properties
  std::ostringstream oss;
  oss << "MANTLE" << (_count++);
  this->properties["name"] = new Property(oss.str(), "Title of the display window");
  this->properties["target"] =
      new Property("window",
                   "Where the image is shown. window: a desktop window on the machine running MANTLE. browser: a panel in the web GUI's "
                   "Displays area (also from another computer). both: both");
  this->properties["target"]->setChoices("window;browser;both");
}

ImageDisplayModule::~ImageDisplayModule() {
  if(this->img != nullptr) delete this->img;
  this->img = nullptr;
}

// macOS windows (AppKit, behind OpenCV's HighGUI) only work on the main thread:
// never run on a worker thread, whatever 'use_thread' says
void ImageDisplayModule::start() {
  if(this->property("use_thread").asBool()) {
    LOGM(MANTLE_WARNING, "use_thread ignored: windows are drawn on the main thread");
    this->property("use_thread").set(false);
  }
  Module::start();
}

void ImageDisplayModule::stop() {
  Module::stop();
  if(!this->window_name.empty()) closeDisplayWindow(this->window_name);
  this->window_name.clear();
  this->closed_name.clear();
}

void ImageDisplayModule::notifyData(DataStream *input) {
  // ensure that input data is IfiImage
  assert(input != nullptr);
  assert(input == this->input);
  assert(input->getFormat() == "cv::Mat" || input->getFormat() == "cv::Mat");

  // out input have been updated !
  this->input->lock();
  if(this->img != nullptr) {
    delete this->img;
    this->img = nullptr;
    this->img = nullptr;
  }
  // browser only: the web GUI streams the input itself, no copy needed
  bool window = this->property("target").asString() != "browser";
  if(window && this->input->getData() != nullptr) this->img = new cv::Mat(static_cast<cv::Mat *>(this->input->getData())->clone());
  this->input->unlock();

  this->notifyUpdate();
}

void ImageDisplayModule::update() {
  if(this->property("target").asString() == "browser") {
    // switched to browser: close the desktop window
    if(!this->window_name.empty()) closeDisplayWindow(this->window_name);
    this->window_name.clear();
    return;
  }
  cv::Mat frame;
  this->input->lock();
  if(this->img != nullptr && !this->img->empty()) frame = *this->img;  // shared header; notifyData replaces, never writes into it
  this->input->unlock();
  if(frame.empty()) return;

  std::string name = this->property("name").asString();

  // the user closed the window: keep it closed until the pipeline restarts
  // (imshow would recreate it on the next frame)
  if(name == this->closed_name) return;
  if(!this->window_name.empty() && name == this->window_name) {
    double visible = -1;
    try {
      visible = cv::getWindowProperty(name, cv::WND_PROP_VISIBLE);
    } catch(cv::Exception &) {}
    if(visible < 1) {
      closeDisplayWindow(name);
      this->window_name.clear();
      this->closed_name = name;
      LOGM(MANTLE_INFO, "window '" << name << "' closed; restart the pipeline to show it again");
      return;
    }
  }
  // resizable window; we letterbox ourselves so the frame stays centered
  // and keeps its aspect when the window is resized or maximized
  if(name != this->window_name) {
    if(!this->window_name.empty()) closeDisplayWindow(this->window_name);
    cv::namedWindow(name, cv::WINDOW_NORMAL | cv::WINDOW_FREERATIO);
    _open_windows++;
    setDockIcon(true);
    this->window_name = name;
    this->window_frame = cv::Size();
  }
  // new window, or the source changed resolution (e.g. input 'scale'): fit the window to it,
  // but no bigger than the screen (macOS would clamp it and the letterbox would be off)
  if(frame.size() != this->window_frame) {
    cv::Size ws = frame.size();
    int sw = 0, sh = 0;
    if(getScreenContentSize(sw, sh) && (ws.width > sw || ws.height > sh)) {
      double f = std::min((double)sw / ws.width, (double)sh / ws.height);
      ws = cv::Size(std::max(1, (int)(ws.width * f)), std::max(1, (int)(ws.height * f)));
    }
    cv::resizeWindow(name, ws.width, ws.height);
    this->window_frame = frame.size();
  }

  // OpenCV (Cocoa) scales the image to fit the window but anchors it at the
  // bottom-left; giving it a canvas with exactly the window's aspect makes it
  // fill the window, so our own black bars do the centering.
  cv::Rect wr(0, 0, 0, 0);
  double backing = 1;
  if(!getWindowContentSize(name, wr.width, wr.height, &backing)) {
    cv::imshow(name, frame);
    return;
  }
  double s = std::min((double)wr.width / frame.cols, (double)wr.height / frame.rows);
  // canvas pixels per window point: up to the screen's (Retina 2, keeps the
  // detail), but no more: a frame bigger than the window's pixels (8K, upscales)
  // is shrunk here once instead of converted and drawn at full size
  double k = s < 1 ? std::min(1 / s, std::max(1.0, backing)) : 1;
  cv::Size canvas((int)std::lround(wr.width * k), (int)std::lround(wr.height * k));
  cv::Size fit((int)std::lround(frame.cols * s * k), (int)std::lround(frame.rows * s * k));
  if(std::abs(canvas.width - fit.width) <= 1 && std::abs(canvas.height - fit.height) <= 1) {
    // same aspect as the window: no bars, only shrink a frame bigger than its pixels
    if(fit.width >= frame.cols - 1) {
      cv::imshow(name, frame);
    } else {
      cv::Mat small;
      cv::resize(frame, small, fit, 0, 0, cv::INTER_LINEAR);
      cv::imshow(name, small);
    }
    return;
  }
  cv::Mat out(canvas, frame.type(), cv::Scalar::all(0));
  cv::Mat roi = out(cv::Rect((canvas.width - fit.width) / 2, (canvas.height - fit.height) / 2, fit.width, fit.height));
  if(fit == frame.size())
    frame.copyTo(roi);
  else
    cv::resize(frame, roi, fit, 0, 0, cv::INTER_LINEAR);
  cv::imshow(name, out);
}

}  // namespace mantle
