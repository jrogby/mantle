#include <algorithm>
#include <atomic>
#include <cmath>

#include <event2/buffer.h>
#include <event2/bufferevent.h>
#include <event2/event.h>
#include <event2/http.h>

#include "../DataStream.h"
#include "../Frame.h"
#include "../Module.h"
#include "../OpenCVCompat.h"
#include "../Pipeline.h"
#include "../Property.h"
#include "Handlers.h"

namespace mantle {

// Observes the watched stream, and makes a small copy of its image on demand.
// Used on the web thread only.
class PreviewModule : public Module {
 public:
  PreviewModule() : Module(MANTLE_MODULE_INPUT) {
    this->is_internal = true;
    this->properties["id"] = new Property(Module::createId("WebStream"));
    this->declareInput(0, &this->input, new DataStreamInfo("stream", "cv::Mat,Frame", "Image to stream on webbrowser"));
  }
  // the source pushed an image (from the producer's thread): send it
  void notifyData(DataStream *source) override { this->fresh = true; }
  void update() override {}
  std::string getName() override { return "Stream"; }
  std::string getDescription() override { return ""; }
  std::string getAuthor() override { return ""; }

  // copies the current image to this->image; false: there is none
  bool copy() {
    if(this->input == nullptr) return false;
    if(this->input->getFormat() == "Frame") {
      // GPU frame: the proxy is made on the GPU (and cached on the frame)
      FramePtr f;
      this->input->lock();
      if(this->input->getData() != nullptr) f = *static_cast<FramePtr *>(this->input->getData());
      this->input->unlock();
      if(!f) return false;
      cv::Size size = this->proxySize(f->width(), f->height());
      this->image = f->bgr(std::min(1.0, (double)size.width / f->width()));  // shared, read-only
      return !this->image.empty();
    }
    this->input->lock();
    auto *src = static_cast<cv::Mat *>(this->input->getData());
    bool ok = src != nullptr && !src->empty();
    if(ok) {
      // resize straight from the source: no full-size copy
      cv::Size size = this->proxySize(src->cols, src->rows);
      if(this->image.u != nullptr && this->image.u->refcount > 1) this->image.release();  // shared with a frame
      if(size == src->size())
        src->copyTo(this->image);
      else
        cv::resize(*src, this->image, size, 0, 0, cv::INTER_AREA);
    }
    this->input->unlock();
    return ok;
  }

  DataStream *input = nullptr;
  std::atomic<bool> fresh{true};  // an image arrived since the last one sent
  cv::Mat image;
  int scale = 1;
  int max = 0;  // longest side of the proxy (0: use scale)

 private:
  // longest side <= max, else 1/scale
  cv::Size proxySize(int w, int h) {
    if(this->max > 0) {
      double f = std::min(1.0, (double)this->max / std::max(w, h));
      return cv::Size(std::max(1, (int)std::lround(w * f)), std::max(1, (int)std::lround(h * f)));
    }
    int div = std::max(1, this->scale);
    return cv::Size(std::max(1, w / div), std::max(1, h / div));
  }
};

// One open preview. Created and freed on the main thread; sent on the server
// thread. The main thread only touches it while the server thread waits for it
// (Server::onMain), so the flags need no lock beyond being atomic.
struct Preview {
  evhttp_request *req = nullptr;
  event_base *base = nullptr;
  PreviewModule module;
  int delay = 100;     // ms between images (at most this often)
  int quality = 100;   // JPEG quality
  double sent_at = 0;  // s, last image sent
  std::string module_id;
  int idx = 0;
  bool any_output = false;  // no output was asked for: use the best one
  bool from_input = false;  // sink module (e.g. ImageDisplay): stream what it receives
  DataStream *source = nullptr;
  std::atomic<bool> closed{false};     // server: the browser closed the connection
  std::atomic<bool> ended{false};      // server: done with it, the main thread frees it
  std::atomic<bool> gone{false};       // main: the source went away, end the stream
  std::atomic<bool> want_best{false};  // server: no image, look for a better output
};

static std::vector<Preview *> previews;  // main thread only

// ---- main thread -------------------------------------------------------------

// the watched module may have been deleted (preset load, pipeline clear...)
static bool sourceAlive(Pipeline &pipeline, const Preview *p) {
  Module *m = pipeline.getModuleById(p->module_id);
  if(m == nullptr) return false;
  if(p->from_input) return p->idx < m->getInputCount() && m->getInput(p->idx) == p->source;
  return p->idx < m->getOutputCount() && m->getOutput(p->idx) == p->source;
}

// some module still has this stream as an output
static bool streamExists(Pipeline &pipeline, DataStream *ds) {
  for(unsigned int i = 0; i < pipeline.size(); i++) {
    Module *m = pipeline.getModule(i);
    for(int k = 0; k < m->getOutputCount(); k++)
      if(m->getOutput(k) == ds) return true;
  }
  return false;
}

static void detach(Pipeline *pipeline, Preview *p) {
  if(p->module.input != nullptr && streamExists(*pipeline, p->module.input))
    p->module.setInput(nullptr);
  else
    p->module.input = nullptr;  // source already freed: don't touch it
}

// The output to show when none was asked for. A GPU frame output first: its
// proxy is made on the GPU, and the image output is not forced to convert full
// frames just for the preview. But not one that stays empty while another has
// an image (Video: files not decoded by VideoToolbox).
static int bestOutput(Module *module) {
  int best = 0, best_score = -1;
  for(int i = 0; i < module->getOutputCount(); i++) {
    DataStream *ds = module->getOutput(i);
    if(ds == nullptr) continue;
    bool frame = ds->getFormat() == "Frame";
    if(!frame && ds->getFormat() != "cv::Mat") continue;
    int score = (ds->getData() != nullptr ? 2 : 0) + (frame ? 1 : 0);
    if(score > best_score) {
      best = i;
      best_score = score;
    }
  }
  return best;
}

void previewMaintain(Pipeline &pipeline) {
  for(auto it = previews.begin(); it != previews.end();) {
    Preview *p = *it;
    if(p->ended) {
      detach(&pipeline, p);
      delete p;
      it = previews.erase(it);
      continue;
    }
    if(!p->gone && !sourceAlive(pipeline, p)) {
      detach(&pipeline, p);
      p->gone = true;  // the server thread ends it; the browser reconnects to the new one
    } else if(!p->gone && p->want_best) {
      p->want_best = false;
      Module *m = pipeline.getModuleById(p->module_id);
      int idx = bestOutput(m);
      if(idx != p->idx) {
        p->idx = idx;
        p->source = m->getOutput(idx);
        p->module.setInput(p->source);
      }
    }
    ++it;
  }
}

int previewCount() { return (int)previews.size(); }

void previewShutdown(Pipeline &pipeline) {
  for(Preview *p : previews) {
    detach(&pipeline, p);  // the pipeline outlives the server: unregister from live streams
    delete p;
  }
  previews.clear();
}

// ---- server thread -----------------------------------------------------------

static void onClose(evhttp_connection *conn, void *arg) { static_cast<Preview *>(arg)->closed = true; }

// bytes of earlier images still waiting to go out to the browser
static size_t backlog(Preview *p) {
  bufferevent *bev = evhttp_connection_get_bufferevent(evhttp_request_get_connection(p->req));
  return bev ? evbuffer_get_length(bufferevent_get_output(bev)) : 0;
}

static double nowSec() { return (double)cv::getTickCount() / cv::getTickFrequency(); }

// false: nothing sent (no image yet)
static bool sendImage(Preview *p) {
  p->module.fresh = false;
  if(!p->module.copy()) {
    if(p->any_output) p->want_best = true;  // the main thread looks
    return false;
  }
  // imencode takes BGR, like the pipeline: no channel swap
  cv::Mat img = p->module.image;
  if(img.depth() != CV_8U) {
    cv::Mat bytes;
    img.convertTo(bytes, CV_8U, 255, 0);
    img = bytes;
  }
  std::vector<uchar> jpeg;
  cv::imencode(".jpg", img, jpeg, {cv::IMWRITE_JPEG_QUALITY, p->quality});

  evbuffer *evb = evbuffer_new();
  evbuffer_add_printf(evb, "--mjpegstream\r\nContent-Type: image/jpeg\r\nContent-Length: %zu\r\n\r\n", jpeg.size());
  evbuffer_add(evb, jpeg.data(), jpeg.size());
  evhttp_send_reply_chunk(p->req, evb);
  evbuffer_free(evb);
  p->sent_at = nowSec();
  return true;
}

static void schedule(Preview *p, int ms);

static void onTimer(evutil_socket_t fd, short events, void *arg) {
  auto *p = static_cast<Preview *>(arg);
  if(p->closed) {
    p->ended = true;  // freed by the main thread
    return;
  }
  if(p->gone) {
    evhttp_connection_set_closecb(evhttp_request_get_connection(p->req), nullptr, nullptr);
    evhttp_send_reply_end(p->req);
    p->ended = true;
    return;
  }
  // Never queue images: a slow browser (or a big image) would fall further and
  // further behind. Send the newest image once the last one has gone out, and
  // only when there is a new one (paused: nothing moves), or once a second.
  if(backlog(p) > 0) return schedule(p, 5);
  bool due = p->module.fresh || nowSec() - p->sent_at > 1.0;
  if(!due || !sendImage(p)) return schedule(p, std::min(p->delay, 10));
  schedule(p, p->delay);
}

static void schedule(Preview *p, int ms) {
  timeval when = {ms / 1000, (ms % 1000) * 1000};
  event_base_once(p->base, -1, EV_TIMEOUT, onTimer, p, &when);
}

// ---- the request (main thread; the stream starts on the server thread) --------

// ?objectname=X[&index=N][&scale=S | &max=PIXELS][&delay=MS][&quality=Q]
void previewStream(Request &r) {
  Module *module = r.module();
  if(module == nullptr) return;

  // modules without outputs (displays, writers) preview the image they receive
  bool from_input = module->getOutputCount() == 0;
  bool any_output = !r.has("index") && !from_input;
  int idx = any_output ? bestOutput(module) : (int)r.getInt("index");
  int count = from_input ? module->getInputCount() : module->getOutputCount();
  if(idx < 0 || idx >= count) return r.error("invalid index");
  if(from_input && module->getInput(idx) == nullptr) return r.error("input not connected");

  auto *p = new Preview();
  p->req = r.raw;
  p->base = evhttp_connection_get_base(evhttp_request_get_connection(r.raw));
  p->module.scale = (int)r.getInt("scale", 1);
  p->module.max = (int)r.getInt("max");
  p->delay = (int)std::max(1L, r.getInt("delay", 100));
  p->quality = (int)std::clamp(r.getInt("quality", 100), 10L, 100L);
  p->module_id = r.get("objectname");
  p->idx = idx;
  p->any_output = any_output;
  p->from_input = from_input;
  p->source = from_input ? module->getInput(idx) : module->getOutput(idx);
  p->module.setInput(p->source);
  previews.push_back(p);

  r.then([p] {
    evhttp_connection *conn = evhttp_request_get_connection(p->req);
    evhttp_add_header(evhttp_request_get_output_headers(p->req), "Content-Type", "multipart/x-mixed-replace; boundary=mjpegstream");
    evhttp_send_reply_start(p->req, HTTP_OK, "OK");
    evhttp_connection_set_closecb(conn, onClose, p);
    // libevent writes 16 KB per loop pass by default: a whole image per pass
    if(bufferevent *bev = evhttp_connection_get_bufferevent(conn)) bufferevent_set_max_single_write(bev, 8 << 20);
    schedule(p, 0);
  });
}

}  // namespace mantle
