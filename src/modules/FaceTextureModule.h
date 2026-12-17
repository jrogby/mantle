#pragma once

#include <string>
#include <vector>
#include "FaceFxBase.h"

namespace mantle {

// Paints a picture onto the face (tiger, skull, clown, makeup or your own PNG)
// that follows the mesh. See FaceTextureModule.cpp.
class FaceTextureModule : public FaceFxBase {
 public:
  FaceTextureModule();
  virtual ~FaceTextureModule();
  virtual std::string statusText();
  void textureChanged() { this->dirty = true; }

 protected:
  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);

 private:
  void makeTexture();  // 'texture' -> this->texture
  void paint(cv::Mat &frame, const std::vector<cv::Point3f> &mesh, double opacity, bool shade);

  cv::Mat texture;  // SIZE x SIZE BGRA, MediaPipe's UV layout
  bool dirty = true;
  int shown = 0, no_mesh = 0;

  MODULE_INTERNALS();
};

}  // namespace mantle
