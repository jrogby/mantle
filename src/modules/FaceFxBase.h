#pragma once

#include <deque>
#include <vector>
#include <map>
#include "../DataGenericContainer.h"
#include "ImageFilterModule.h"
#include <opencv2/dnn.hpp>
#include "OnnxModel.h"
#include "../SeqHistory.h"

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
    double openness = 1;            // eyelid opening (0 closed .. ~0.3 open), 1 if unknown
    double pose_weight = 1;         // HeadPose: 0..1, effects fade out as the head turns away (1 without HeadPose)
    double trigger = 1;             // 0..1, see addTriggerProperties(); already part of pose_weight
    std::vector<cv::Point3f> mesh;  // FaceMesh 'mesh478': 478 points, px, empty without it
    bool has_expressions = false;
    std::map<std::string, float> expressions;  // FaceMesh 'expr_*' without the prefix: smile, mouth_open, ... 0..1
    std::vector<cv::Point2f> pts68;            // FaceLandmarks 'points68' (iBUG 68 points), empty without it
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
  // 'trigger': the effect runs only while (or is switched by) an expression
  // FaceMesh sees. A subclass calls this in its constructor; the base then
  // scales each person's pose_weight (and sets 'trigger').
  void addTriggerProperties();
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
  // NxN 32FC1 box mask with a blurred border of 'feather' * N (cached)
  const cv::Mat &featherMask(int N, double feather);
  // the 'max_faces' largest faces of at least 'min_face' px that are usable;
  // the others are reported to the debug markers as skipped
  std::vector<const Person *> largestFaces(const std::vector<Person> &people, bool (*usable)(const Person &) = nullptr);
  // the 5 landmarks in the aligned crop of M, as a fraction of its size N
  static void alignedShape(const Person &p, const cv::Mat &M, int N, cv::Point2f out[5]);
  // Parse a face/gaze list stream (FaceDetector 'faces' ...) into people with
  // NORMALIZED coordinates (0..1); scale with toPixels(). Locks the stream.
  static void readPeople(DataStream *input, std::vector<Person> &people, long *seq = nullptr);

  // Data from side inputs (faces, masks) kept by frame number, so the image of
  // frame N is paired with the data of frame N, not with whatever arrived last
  // (a slow module on its own thread would paste faces a frame off: ghosting).
  template <class T>
  using BySeq = SeqHistory<T>;
  // Frame masks (8UC1, e.g. from FaceMask) of a side input. Call with the module locked.
  struct MaskInput {
    BySeq<cv::Mat> masks;
    int age = 1000;                         // frames since the last mask
    void read(DataStream *input);           // copies the current mask (gray or BGR)
    cv::Mat pick(long seq, cv::Size size);  // shared, read-only; empty when stale or another size
    void clear() { this->masks.clear(); }
  };
  static void toPixels(Person &p, float W, float H);
  static cv::Scalar sc(const cv::Vec3f &c, float k = 1.f) { return cv::Scalar(c[0] * k, c[1] * k, c[2] * k); }

  std::vector<Particle> particles;
  cv::RNG rng;

 private:
  cv::Mat feather_mask;
  double feather_value = -1;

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

  struct Trigger {
    bool on = false, armed = true;  // toggle
    double value = 0;               // eased
    int unseen = 0;
  };
  std::map<int, Trigger> triggers;  // by face id
  bool trigger_props = false, trigger_error = false;
  void applyTrigger(std::vector<Person> &people, double dt);

  DataStream *input_data;
  BySeq<std::vector<Person> > in_people;
  int in_age;
  int64 last_tick;
  double time_s;
};

}  // namespace mantle
