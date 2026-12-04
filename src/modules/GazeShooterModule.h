#pragma once

#include "FaceFxBase.h"

namespace mantle {

/* Fun: shoot drifting rocks by looking at them. See GazeShooterModule.cpp. */
class GazeShooterModule : public FaceFxBase {
 public:
  GazeShooterModule();
  virtual ~GazeShooterModule();
  virtual void stop();

 protected:
  struct Rock {
    int id;
    cv::Point2f p, v, target;
    float r, rot, rot_v, lock;
    std::vector<cv::Point2f> shape;
  };
  struct Boom {
    cv::Point2f p;
    float r, age;
  };
  struct Player {
    bool has = false, closed = false, has_eyes = false;
    cv::Point2f base, cross, eye[2], fire_at;
    cv::Rect2f face;
    float fire = 0;
  };
  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
  void resetGame();
  void spawnRock(int W, int H, float diff);
  void explode(cv::Point2f p, float r, cv::Vec3f col);

  std::vector<Rock> rocks;
  std::vector<Boom> booms;
  std::map<int, Player> players;
  int score{}, lives{}, next_rock{}, combo{};
  double spawn_t{}, combo_t{};
  float bomb{}, shake{}, hit_flash{};
  bool game_over{};

  MODULE_INTERNALS();
};

}  // namespace mantle
