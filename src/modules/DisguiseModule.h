#pragma once

#include "FaceFxBase.h"

namespace mantle {

/* Fun: drawn AR disguises that follow the head. See DisguiseModule.cpp. */
class DisguiseModule : public FaceFxBase {
 public:
  DisguiseModule();
  virtual ~DisguiseModule();
  virtual void stop();

 protected:
  struct State {
    bool has = false, closed = false;
    int outfit = 0;
  };
  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
  void drawOutfit(cv::Mat &frame, cv::Mat &overlay, cv::Mat &light, int outfit, const Person &p, double t);
  std::map<int, State> state;

  MODULE_INTERNALS();
};

}  // namespace mantle
