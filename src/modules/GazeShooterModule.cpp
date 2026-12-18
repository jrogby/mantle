/*
 * GazeShooter: a game played with your eyes.
 *
 * Input 0 "image": camera image. Input 1 "faces": EyeTracker2 gaze (aim with
 * your eyes) or FaceDetector faces (aim with your nose).
 *
 * Rocks drift across the picture. Your crosshair is where you look (the
 * average gaze counts as the centre, so no calibration is needed). Keep the
 * crosshair on a rock to lock it; when the lock completes, lasers from your
 * eyes blow it up. A blink drops a bomb that clears every rock (recharges).
 * A rock that reaches your face costs a life. Three lives; game over shows
 * the score, blink to restart. Several people play together (shared score).
 */

#include <cmath>
#include <sstream>
#include "GazeShooterModule.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(
    GazeShooter, "native",
    "Fun: a game. Rocks drift across the camera; look at one to lock it and lasers from your eyes blow it up, blink to drop a bomb. Rocks "
    "reaching your face cost lives. Connect EyeTracker2 'gaze' (or FaceDetector 'faces') and the tracker's 'source' image.");
MODULE_CLASSIFY(GazeShooter, "face-fx", "cpu", "fx");

GazeShooterModule::GazeShooterModule() : FaceFxBase() {
  MODULE_INIT();
  this->properties["difficulty"] = new Property(1.0, "Rock speed and spawn rate (0.5 relaxed .. 3 frantic)");
  this->properties["lock_time"] = new Property(0.35, "Seconds the crosshair must stay on a rock to fire");
  this->properties["reach"] = new Property(2.2, "How far the crosshair moves for a given eye movement");
  this->properties["smoothing"] = new Property(0.6, "Crosshair smoothing (0 = raw, 1 = very smooth)");
  this->properties["mirror"] = new Property(true, "Mirror the picture (natural when you look at yourself)");
  this->properties["darken"] = new Property(0.45, "Darken the camera image behind the game");
  this->properties["restart"] = new Property(false, "Set to restart the game");
  this->resetGame();
}

GazeShooterModule::~GazeShooterModule() {}

void GazeShooterModule::stop() {
  FaceFxBase::stop();
  this->resetGame();
  this->players.clear();
}

void GazeShooterModule::resetGame() {
  this->rocks.clear();
  this->booms.clear();
  this->score = 0;
  this->lives = 3;
  this->game_over = false;
  this->spawn_t = 0;
  this->bomb = 1.f;
  this->shake = 0;
  this->hit_flash = 0;
  this->next_rock = 1;
  this->combo = 0;
  this->combo_t = 0;
}

void GazeShooterModule::spawnRock(int W, int H, float diff) {
  Rock r;
  r.id = this->next_rock++;
  int side = this->rng.uniform(0, 4);
  float m = 40;
  if(side == 0)
    r.p = cv::Point2f(-m, this->rng.uniform(0.f, (float)H));
  else if(side == 1)
    r.p = cv::Point2f(W + m, this->rng.uniform(0.f, (float)H));
  else if(side == 2)
    r.p = cv::Point2f(this->rng.uniform(0.f, (float)W), -m);
  else
    r.p = cv::Point2f(this->rng.uniform(0.f, (float)W), H + m);
  r.target = cv::Point2f(this->rng.uniform(W * 0.3f, W * 0.7f), this->rng.uniform(H * 0.3f, H * 0.7f));
  cv::Point2f d = r.target - r.p;
  float sp = this->rng.uniform(40.f, 90.f) * diff * std::max(0.6f, H / 480.f);
  r.v = d * (sp / std::max(1.f, (float)cv::norm(d)));
  r.r = this->rng.uniform(18.f, 40.f) * std::max(0.6f, H / 480.f);
  r.rot = this->rng.uniform(0.f, 6.28f);
  r.rot_v = this->rng.uniform(-1.5f, 1.5f);
  r.lock = 0;
  int n = this->rng.uniform(7, 11);
  for(int i = 0; i < n; i++) {
    float a = i * 6.2832f / n;
    float k = this->rng.uniform(0.7f, 1.15f);
    r.shape.push_back(cv::Point2f(std::cos(a) * k, std::sin(a) * k));
  }
  this->rocks.push_back(r);
}

void GazeShooterModule::explode(cv::Point2f p, float r, cv::Vec3f col) {
  for(int i = 0; i < 50; i++) {
    double a = this->rng.uniform(0.0, 6.2832);
    emit(p, cv::Point2f((float)std::cos(a), (float)std::sin(a)) * this->rng.uniform(60.f, 400.f), this->rng.uniform(0.4f, 1.0f), 2.5f, col,
         2.f, 80.f);
  }
  Boom b;
  b.p = p;
  b.r = r;
  b.age = 0;
  this->booms.push_back(b);
}

void GazeShooterModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  const int W = frame.cols, H = frame.rows;
  float unit = std::max(0.6f, H / 480.f);
  bool mirror = this->property("mirror").asBool();
  float diff = (float)this->property("difficulty").asDouble();
  double lock_time = std::max(0.05, this->property("lock_time").asDouble());
  float reach = (float)this->property("reach").asDouble();
  double smoothing = std::min(0.98, std::max(0.0, this->property("smoothing").asDouble()));
  if(this->property("restart").asBool()) {
    this->resetGame();
    this->property("restart").set(false);
  }

  if(mirror) cv::flip(frame, frame, 1);
  double darken = this->property("darken").asDouble();
  if(darken > 0) frame.convertTo(frame, -1, 1.0 - std::min(0.97, darken), 0);
  cv::Mat light = cv::Mat::zeros(frame.size(), CV_32FC3);
  const cv::Vec3f cyan(1.0f, 0.9f, 0.3f), red(0.2f, 0.25f, 1.0f), orange(0.2f, 0.6f, 1.0f), white(1, 1, 1);

  // ---- players: crosshair per person
  std::map<int, Player> next;
  bool any_blink = false;
  for(size_t i = 0; i < people.size(); i++) {
    const Person &p = people[i];
    Player pl = this->players.count(p.id) ? this->players[p.id] : Player();
    cv::Point2f raw;
    if(p.has_gaze) {
      cv::Point2f g = p.gaze;
      if(!pl.has) pl.base = g;
      pl.base += (g - pl.base) * (float)(1.0 - std::exp(-dt / 6.0));
      g = cv::Point2f(0.5f, 0.5f) + (g - pl.base) * reach;
      raw = cv::Point2f((mirror ? g.x : 1 - g.x) * W, g.y * H);
    } else if(p.has_nose) {
      cv::Point2f c(p.box.x + p.box.width / 2, p.box.y + p.box.height * 0.45f);
      cv::Point2f n = p.nose - c;  // nose offset = head direction
      raw = cv::Point2f(W / 2.f + (mirror ? n.x : -n.x) * 10.f, H / 2.f + (n.y - p.box.height * 0.1f) * 10.f);
    } else
      raw = cv::Point2f(W / 2.f, H / 2.f);
    raw.x = std::min((float)W - 1, std::max(0.f, raw.x));
    raw.y = std::min((float)H - 1, std::max(0.f, raw.y));
    if(!pl.has) {
      pl.cross = raw;
      pl.has = true;
    }
    pl.cross += (raw - pl.cross) * (float)(1.0 - std::pow(smoothing, dt * 30.0));
    pl.eye[0] = mirror ? cv::Point2f(W - 1 - p.eye[0].x, p.eye[0].y) : p.eye[0];
    pl.eye[1] = mirror ? cv::Point2f(W - 1 - p.eye[1].x, p.eye[1].y) : p.eye[1];
    pl.has_eyes = p.has_eyes;
    pl.face = mirror ? cv::Rect2f(W - p.box.x - p.box.width, p.box.y, p.box.width, p.box.height) : p.box;
    bool closed = p.blink || p.openness < 0.12;
    if(closed && !pl.closed) any_blink = true;
    pl.closed = closed;
    pl.fire = std::max(0.f, pl.fire - (float)dt * 4);
    next[p.id] = pl;
  }
  this->players.swap(next);

  if(this->game_over) {
    if(any_blink) this->resetGame();
  } else {
    // ---- bomb on blink
    this->bomb = std::min(1.f, this->bomb + (float)dt / 6.f);
    if(any_blink && this->bomb >= 1.f && !this->rocks.empty()) {
      for(size_t r = 0; r < this->rocks.size(); r++) {
        explode(this->rocks[r].p, this->rocks[r].r, orange);
        this->score += 5;
      }
      this->rocks.clear();
      this->bomb = 0;
      this->shake = 1.f;
      Boom b;
      b.p = cv::Point2f(W / 2.f, H / 2.f);
      b.r = std::max(W, H) * 0.5f;
      b.age = 0;
      this->booms.push_back(b);
    }

    // ---- spawn
    this->spawn_t -= dt;
    if(this->spawn_t <= 0 && (int)this->rocks.size() < 3 + (int)(diff * 3)) {
      this->spawnRock(W, H, diff);
      this->spawn_t = this->rng.uniform(0.6, 1.6) / diff;
    }

    // ---- rocks: move, lock, hit
    this->combo_t = std::max(0.0, this->combo_t - dt);
    if(this->combo_t <= 0) this->combo = 0;
    std::vector<Rock> keep;
    for(size_t r = 0; r < this->rocks.size(); r++) {
      Rock &k = this->rocks[r];
      k.p += k.v * (float)dt;
      k.rot += k.rot_v * (float)dt;
      bool dead = false;
      // lock by any player's crosshair
      bool on = false;
      for(std::map<int, Player>::iterator it = this->players.begin(); it != this->players.end(); it++) {
        Player &pl = it->second;
        if(cv::norm(pl.cross - k.p) < k.r * 1.3f + 10 * unit) {
          on = true;
          k.lock += (float)(dt / lock_time);
          if(k.lock >= 1.f) {
            pl.fire = 1.f;
            pl.fire_at = k.p;
            this->combo++;
            this->combo_t = 2.0;
            this->score += 10 * this->combo;
            explode(k.p, k.r, cyan);
            dead = true;
            break;
          }
        }
      }
      if(!on) k.lock = std::max(0.f, k.lock - (float)dt * 2);
      // reaching a face: lose a life
      if(!dead)
        for(std::map<int, Player>::iterator it = this->players.begin(); it != this->players.end(); it++) {
          cv::Rect2f f = it->second.face;
          cv::Point2f fc(f.x + f.width / 2, f.y + f.height / 2);
          if(cv::norm(fc - k.p) < f.width * 0.55f + k.r) {
            explode(k.p, k.r, red);
            this->lives--;
            this->shake = 1.f;
            this->hit_flash = 1.f;
            dead = true;
            if(this->lives <= 0) this->game_over = true;
            break;
          }
        }
      // drifted out on the far side
      if(!dead && (k.p.x < -80 || k.p.x > W + 80 || k.p.y < -80 || k.p.y > H + 80)) dead = true;
      if(!dead) keep.push_back(k);
    }
    this->rocks.swap(keep);
  }

  // ---- draw rocks
  for(size_t r = 0; r < this->rocks.size(); r++) {
    const Rock &k = this->rocks[r];
    std::vector<cv::Point> pts;
    float cs = std::cos(k.rot), sn = std::sin(k.rot);
    for(size_t i = 0; i < k.shape.size(); i++) {
      cv::Point2f q = k.shape[i] * k.r;
      pts.push_back(cv::Point((int)(k.p.x + q.x * cs - q.y * sn), (int)(k.p.y + q.x * sn + q.y * cs)));
    }
    cv::fillPoly(frame, pts, cv::Scalar(70, 70, 80), cv::LINE_AA);
    cv::polylines(frame, pts, true, cv::Scalar(170, 170, 190), std::max(1, (int)(2 * unit)), cv::LINE_AA);
    cv::Vec3f hot = red * k.lock + cv::Vec3f(0.3f, 0.3f, 0.3f) * (1 - k.lock);
    cv::polylines(light, pts, true, sc(hot, 0.5f + 0.5f * k.lock), 1, cv::LINE_AA);
    if(k.lock > 0) {
      // lock ring filling up
      cv::ellipse(light, k.p, cv::Size((int)(k.r * 1.5f), (int)(k.r * 1.5f)), -90, 0, 360 * k.lock, sc(red, 1.2f),
                  std::max(1, (int)(3 * unit)), cv::LINE_AA);
    }
  }

  // ---- lasers, crosshairs, explosions, particles
  for(std::map<int, Player>::iterator it = this->players.begin(); it != this->players.end(); it++) {
    Player &pl = it->second;
    if(pl.fire > 0 && pl.has_eyes)
      for(int e = 0; e < 2; e++) glowLine(light, pl.eye[e], pl.fire_at, cyan * pl.fire, 6.f * unit * pl.fire, 1.f);
    float cr = 18 * unit;
    cv::Point2f c = pl.cross;
    float pulse = 0.8f + 0.2f * (float)std::sin(t * 8);
    cv::circle(light, c, (int)(cr * pulse), sc(cyan, 0.9f), std::max(1, (int)(2 * unit)), cv::LINE_AA);
    for(int a = 0; a < 4; a++) {
      cv::Point2f d(a % 2 ? 1.f : 0.f, a % 2 ? 0.f : 1.f);
      if(a >= 2) d = -d;
      cv::line(light, c + d * (cr * 0.5f), c + d * (cr * 1.5f), sc(cyan, 1.f), std::max(1, (int)(2 * unit)), cv::LINE_AA);
    }
    glowDot(light, c, cyan * 0.6f, 3 * unit);
  }
  std::vector<Boom> keepb;
  for(size_t i = 0; i < this->booms.size(); i++) {
    Boom b = this->booms[i];
    b.age += (float)dt;
    if(b.age > 0.6f) continue;
    float a = b.age / 0.6f;
    cv::circle(light, b.p, (int)(b.r * (0.5f + 2.5f * a)), sc(orange, (1 - a) * 1.5f), std::max(1, (int)(8 * (1 - a) * unit)), cv::LINE_AA);
    keepb.push_back(b);
  }
  this->booms.swap(keepb);
  this->updateParticles(dt);
  this->drawParticles(light, 1.2f);
  addGlow(frame, light, 1.0);

  // ---- screen shake + hit flash
  this->shake = std::max(0.f, this->shake - (float)dt * 3);
  if(this->shake > 0) {
    float s = this->shake * 10 * unit;
    double m[6] = {1.0, 0.0, (double)this->rng.uniform(-s, s), 0.0, 1.0, (double)this->rng.uniform(-s, s)};
    cv::Mat M = cv::Mat(2, 3, CV_64F, m).clone();
    cv::warpAffine(frame, frame, M, frame.size(), cv::INTER_LINEAR, cv::BORDER_REFLECT);
  }
  this->hit_flash = std::max(0.f, this->hit_flash - (float)dt * 3);
  if(this->hit_flash > 0) frame += cv::Scalar(0, 0, 160 * this->hit_flash);

  // ---- HUD
  auto txt = [&](const std::string &s, cv::Point p, double sz, cv::Scalar c, int th) {
    cv::putText(frame, s, p, cv::FONT_HERSHEY_DUPLEX, sz, cv::Scalar(0, 0, 0), th + 3, cv::LINE_AA);
    cv::putText(frame, s, p, cv::FONT_HERSHEY_DUPLEX, sz, c, th, cv::LINE_AA);
  };
  std::ostringstream ss;
  ss << "SCORE " << this->score;
  txt(ss.str(), cv::Point((int)(16 * unit), (int)(34 * unit)), 0.9 * unit, cv::Scalar(255, 240, 200), 2);
  if(this->combo > 1) {
    std::ostringstream cs;
    cs << "x" << this->combo << " COMBO";
    txt(cs.str(), cv::Point((int)(16 * unit), (int)(62 * unit)), 0.6 * unit, cv::Scalar(80, 220, 255), 1);
  }
  for(int i = 0; i < 3; i++) {
    cv::Point c((int)(W - 24 * unit - i * 28 * unit), (int)(26 * unit));
    cv::Scalar col = i < this->lives ? cv::Scalar(70, 70, 255) : cv::Scalar(60, 60, 60);
    cv::circle(frame, c, (int)(9 * unit), col, cv::FILLED, cv::LINE_AA);
    cv::circle(frame, c, (int)(9 * unit), cv::Scalar(0, 0, 0), 1, cv::LINE_AA);
  }
  // bomb meter
  int bw = (int)(120 * unit), bh = (int)(8 * unit), bx = W - bw - (int)(16 * unit), by = (int)(44 * unit);
  cv::rectangle(frame, cv::Rect(bx, by, bw, bh), cv::Scalar(0, 0, 0), cv::FILLED);
  cv::rectangle(frame, cv::Rect(bx, by, (int)(bw * this->bomb), bh), this->bomb >= 1 ? cv::Scalar(80, 220, 255) : cv::Scalar(120, 120, 120),
                cv::FILLED);
  cv::rectangle(frame, cv::Rect(bx, by, bw, bh), cv::Scalar(200, 200, 200), 1);
  txt(this->bomb >= 1 ? "BLINK = BOMB" : "BOMB", cv::Point(bx, by + (int)(24 * unit)), 0.45 * unit, cv::Scalar(220, 220, 220), 1);
  if(this->game_over) {
    txt("GAME OVER", cv::Point((int)(W / 2 - 150 * unit), (int)(H / 2)), 1.6 * unit, cv::Scalar(80, 80, 255), 3);
    txt("blink to restart", cv::Point((int)(W / 2 - 95 * unit), (int)(H / 2 + 40 * unit)), 0.7 * unit, cv::Scalar(230, 230, 230), 1);
  } else if(this->players.empty()) {
    txt("show your face to play", cv::Point((int)(W / 2 - 150 * unit), (int)(H / 2)), 0.8 * unit, cv::Scalar(230, 230, 230), 1);
  }
}

}  // namespace mantle
