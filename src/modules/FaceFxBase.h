#pragma once

#include <deque>
#include <vector>
#include <map>
#include "../DataGenericContainer.h"
#include "ImageFilterModule.h"
#include <opencv2/dnn.hpp>
#include "OnnxModel.h"

namespace mantle {

/*
 * Base for the visual effect modules (LaserEyes, ThermalScan, NeonGaze).
 * Input 0: camera image. Input 1: face or gaze data (FaceDetector 'faces',
 * MultiPersonTracker 'faces', EyeTracker/EyeTracker2 'gaze').
 * The data list is copied in notifyData (producer thread) and handed to
 * render() as pixel coordinates, together with the frame time step.
 */
class FaceFxBase : public ImageFilterModule {
 public:
  FaceFxBase();
  virtual ~FaceFxBase();
  virtual void notifyData(DataStream *input);
  virtual void stop();

  struct Person {
    int id = 0;
    cv::Rect2f box;  // face box, px
    bool has_eyes = false;
    cv::Point2f eye[2];  // image-left, image-right (iris when available), px
    bool has_nose = false;
    cv::Point2f nose;  // px
    bool has_mouth = false;
    cv::Point2f mouth[2];  // mouth corners, image-left / image-right, px
    bool has_gaze = false;
    cv::Point2f gaze;           // gaze point on the screen, 0..1 (viewer's screen)
    double yaw = 0, pitch = 0;  // deg, image-right / up positive
    bool blink = false;
    double openness = 1;  // eyelid opening (0 closed .. ~0.3 open), 1 if unknown
  };

  struct Particle {
    cv::Point2f p, v;
    float life, max_life, size;
    cv::Vec3f color;  // BGR 0..1
    float drag;
    float gravity;
  };

 protected:
  void applyFilter(cv::Mat &image);

  // Debug markers (opt-in: a subclass calls addDebugProperties() in its
  // constructor). render() reports each face; the markers are drawn on the
  // image output after render(), when the 'markers' property is on.
  enum DebugState { DEBUG_RAN, DEBUG_REUSED, DEBUG_SKIPPED };
  void addDebugProperties();
  bool debugOn() const { return this->debug_on; }
  // a face the module worked on: aligned crop M (frame -> N x N), note e.g. "24 ms"
  void debugFace(const Person &p, const cv::Mat &M, int N, DebugState state, const std::string &note);
  // faces of 'people' not in 'used': skipped, with the reason
  void debugSkipped(const std::vector<Person> &people, const std::vector<const Person *> &used, float min_face, bool need_landmarks);
  static double msSince(int64 tick) { return (cv::getTickCount() - tick) * 1000.0 / cv::getTickFrequency(); }
  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) = 0;

  // helpers for subclasses
  void updateParticles(double dt);
  void drawParticles(cv::Mat &light, float streak = 1.f);  // additive, CV_32FC3 light layer
  void emit(cv::Point2f p, cv::Point2f v, float life, float size, cv::Vec3f color, float drag = 1.5f, float gravity = 0.f);
  static void addGlow(cv::Mat &frame, const cv::Mat &light, double glow, double gain = 1.0);  // frame 8UC3, light 32FC3
  static cv::Vec3f hsv(float h, float s, float v);                                            // h 0..1 -> BGR 0..1
  static void glowLine(cv::Mat &light, cv::Point2f a, cv::Point2f b, cv::Vec3f c, float width, float core = 1.f);
  static void glowDot(cv::Mat &light, cv::Point2f p, cv::Vec3f c, float radius);
  // eye axis of a person: center between the eyes, unit = eye distance, angle of the axis (rad)
  static void eyeFrame(const Person &p, cv::Point2f &center, float &unit, float &angle);
  // similarity transform frame -> aligned size x size face crop, 5-point template
  // "ffhq" (GFPGAN, CodeFormer, GPEN-512) or "arcface_128" (GPEN-256, tighter crop);
  // false without eye/nose/mouth landmarks
  static bool alignFace(const Person &p, const std::string &tmpl, int size, cv::Mat &M);
  static const char *templateChoices() { return "ffhq;arcface_128;arcface_112"; }
  // Blend an aligned NxN face (8UC3) back into the frame through the inverse of M.
  // soft: NxN 32FC1 mask in aligned space (0..1); frame_mask: optional 8UC1
  // frame-size mask (e.g. FaceMask) multiplied in; blend: overall 0..1.
  static void pasteAligned(cv::Mat &frame, const cv::Mat &face, const cv::Mat &M, const cv::Mat &soft, double blend,
                           const cv::Mat &frame_mask = cv::Mat());
  // NxN 32FC1 box mask with a blurred border of 'feather' * N
  static cv::Mat featherMask(int N, double feather);
  // Parse a face/gaze list stream (FaceDetector 'faces' ...) into people with
  // NORMALIZED coordinates (0..1); scale with toPixels(). Locks the stream.
  static void readPeople(DataStream *input, std::vector<Person> &people, long *seq = nullptr);

  // Data from side inputs (faces, masks) kept by frame number, so the image of
  // frame N is paired with the data of frame N, not with whatever arrived last
  // (a slow module on its own thread would paste faces a frame off: ghosting).
  template <class T>
  struct BySeq {
    std::deque<std::pair<long, T> > items;
    void add(long seq, const T &v) {
      if(!items.empty() && seq < items.back().first) items.clear();  // looped / seeked back
      items.push_back(std::make_pair(seq, v));
      while(items.size() > 16) items.pop_front();
    }
    // the item for frame 'seq'; else the newest before it; else the oldest.
    // off = frames between the item and 'seq'. False if empty
    bool pick(long seq, T &out, long *off = nullptr) const {
      if(items.empty()) return false;
      const std::pair<long, T> *best = nullptr;
      for(const auto &it : items)
        if(it.first <= seq && (best == nullptr || it.first >= best->first)) best = &it;
      if(best == nullptr) best = &items.front();
      out = best->second;
      if(off) *off = seq - best->first;
      return true;
    }
    void clear() { items.clear(); }
  };
  static void toPixels(Person &p, float W, float H);
  static cv::Scalar sc(const cv::Vec3f &c, float k = 1.f) { return cv::Scalar(c[0] * k, c[1] * k, c[2] * k); }

  std::vector<Particle> particles;
  cv::RNG rng;

 private:
  struct DebugFace {
    Person p;
    cv::Mat M;
    int N;
    DebugState state;
    std::string note;
  };
  std::vector<DebugFace> debug_faces;
  bool debug_props = false, debug_on = false;
  void drawDebug(cv::Mat &frame);

  DataStream *input_data;
  BySeq<std::vector<Person> > in_people;
  int in_age;
  int64 last_tick;
  double time_s;
};

}  // namespace mantle
