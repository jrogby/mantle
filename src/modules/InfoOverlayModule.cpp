/*
 * InfoOverlay: draws a label and what the pipeline runs (each module's model,
 * inference engine, status and timing) on top of the image, so a window or a
 * recording shows which setup produced it.
 */

#include "InfoOverlayModule.h"
#include "../Log.h"
#include "../Pipeline.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(InfoOverlay, "native",
               "Draws a text label and, optionally, a line per module (type, model, inference engine, status, ms per frame) on the "
               "image, to see which setup is running or to stamp it into a recording. Place it right before ImageDisplay or "
               "VideoWriter.");
MODULE_CLASSIFY(InfoOverlay, "utility", "cpu", "benchmark");

InfoOverlayModule::InfoOverlayModule() : ImageFilterModule() {
  MODULE_INIT();
  this->properties["text"] = new Property("", "Label drawn first (e.g. the preset name); empty = none");
  this->properties["modules"] = new Property(true, "One line per module of the pipeline: model, engine, status");
  this->properties["timing"] = new Property(true, "Add each module's processing time (ms) and fps");
  this->properties["position"] = new Property("top-left", "Corner of the text block");
  this->properties["position"]->setChoices("top-left;top-right;bottom-left;bottom-right");
  this->properties["size"] = new Property(1.0, "Text size, 1 = readable at the image's own resolution");
  this->properties["size"]->setMin(0.2);
  this->properties["size"]->setMax(5.0);
}

InfoOverlayModule::~InfoOverlayModule() {}

// Hershey fonts are ASCII only
static std::string ascii(const std::string &s) {
  std::string o;
  for(size_t i = 0; i < s.size(); i++) {
    unsigned char c = (unsigned char)s[i];
    if(c < 0x80) {
      o += (char)c;
    } else if(s.compare(i, 2, "\xc2\xb7") == 0) {  // middle dot
      o += "|";
      i++;
    } else if(s.compare(i, 2, "\xc2\xb0") == 0) {  // degree
      o += " deg";
      i++;
    } else if(s.compare(i, 3, "\xe2\x80\xa6") == 0) {  // ellipsis
      o += "...";
      i += 2;
    } else if((c & 0xe0) == 0xc0) {
      i += 1;
    } else if((c & 0xf0) == 0xe0) {
      i += 2;
    } else if((c & 0xf8) == 0xf0) {
      i += 3;
    }
  }
  return o;
}

void InfoOverlayModule::applyFilter(cv::Mat &image) {
  cv::Mat &out = *this->output_buffer;
  if(image.channels() == 1)
    cv::cvtColor(image, out, cv::COLOR_GRAY2BGR);
  else
    image.copyTo(out);

  std::vector<std::string> lines;
  std::string text = this->property("text").asString();
  if(!text.empty()) lines.push_back(ascii(text));
  Pipeline *p = dynamic_cast<Pipeline *>(this->owner);
  if(p != nullptr && this->property("modules").asBool()) {
    bool timing = this->property("timing").asBool();
    for(unsigned int i = 0; i < p->size(); i++) {
      Module *m = p->getModule(i);
      if(m == nullptr || m == this) continue;
      std::string name = m->getName();
      if(name == "ImageDisplay" || name == "InfoOverlay") continue;
      std::ostringstream l;
      l << m->property("id").asString() << " (" << name << ")";
      std::string info = m->infoText(), status = m->statusText();
      if(!info.empty()) l << ": " << info;
      if(m->isBypassed()) l << " [bypassed]";
      if(!status.empty()) l << " | " << status;
      if(timing) {
        char buf[64];
        snprintf(buf, sizeof(buf), " | %.1f ms %.1f fps", m->processTime() * 1000, m->stats.average_fps);
        l << buf;
      }
      lines.push_back(ascii(l.str()));
    }
  }
  if(lines.empty()) return;

  double scale = std::max(0.2, out.rows / 1080.0 * 0.6 * this->property("size").asDouble());
  int thick = std::max(1, (int)std::lround(scale * 1.6));
  int base = 0, lh = 0, w = 0;
  for(const std::string &l : lines) {
    cv::Size sz = cv::getTextSize(l, cv::FONT_HERSHEY_SIMPLEX, scale, thick, &base);
    lh = std::max(lh, sz.height + base + thick * 3);
    w = std::max(w, sz.width);
  }
  int pad = lh / 2, bw = w + 2 * pad, bh = lh * (int)lines.size() + pad;
  std::string pos = this->property("position").asString();
  int x = pos.find("right") != std::string::npos ? out.cols - bw - pad : pad;
  int y = pos.find("bottom") != std::string::npos ? out.rows - bh - pad : pad;
  cv::Rect box = cv::Rect(x, y, bw, bh) & cv::Rect(0, 0, out.cols, out.rows);
  if(box.area() > 0) {
    cv::Mat roi = out(box);
    roi.convertTo(roi, -1, 0.35, 0);  // darken behind the text
  }
  for(size_t i = 0; i < lines.size(); i++) {
    cv::Point o(x + pad, y + pad / 2 + lh * (int)(i + 1) - base - thick);
    cv::Scalar col = i == 0 && !text.empty() ? cv::Scalar(80, 220, 255) : cv::Scalar(235, 235, 235);
    cv::putText(out, lines[i], o, cv::FONT_HERSHEY_SIMPLEX, scale, col, thick, cv::LINE_AA);
  }
}

}  // namespace mantle
