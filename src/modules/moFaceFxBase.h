#ifndef MO_FACEFX_BASE_H
#define MO_FACEFX_BASE_H

#include <vector>
#include <map>
#include "../moDataGenericContainer.h"
#include "moImageFilterModule.h"

/*
 * Base for the visual effect modules (LaserEyes, ThermalScan, NeonGaze).
 * Input 0: camera image. Input 1: face or gaze data (FaceDetector 'faces',
 * MultiPersonTracker 'faces', EyeTracker/EyeTracker2 'gaze').
 * The data list is copied in notifyData (producer thread) and handed to
 * render() as pixel coordinates, together with the frame time step.
 */
class moFaceFxBase : public moImageFilterModule {
public:
	moFaceFxBase();
	virtual ~moFaceFxBase();
	virtual void notifyData(moDataStream *input);
	virtual void stop();

	struct Person {
		int id = 0;
		cv::Rect2f box;                 // face box, px
		bool has_eyes = false;
		cv::Point2f eye[2];             // image-left, image-right (iris when available), px
		bool has_nose = false;
		cv::Point2f nose;               // px
		bool has_mouth = false;
		cv::Point2f mouth[2];           // mouth corners, image-left / image-right, px
		bool has_gaze = false;
		cv::Point2f gaze;               // gaze point on the screen, 0..1 (viewer's screen)
		double yaw = 0, pitch = 0;      // deg, image-right / up positive
		bool blink = false;
		double openness = 1;            // eyelid opening (0 closed .. ~0.3 open), 1 if unknown
	};

	struct Particle {
		cv::Point2f p, v;
		float life, max_life, size;
		cv::Vec3f color;                // BGR 0..1
		float drag;
		float gravity;
	};

protected:
	void applyFilter(cv::Mat &image);
	virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) = 0;

	// helpers for subclasses
	void updateParticles(double dt);
	void drawParticles(cv::Mat &light, float streak = 1.f);   // additive, CV_32FC3 light layer
	void emit(cv::Point2f p, cv::Point2f v, float life, float size, cv::Vec3f color, float drag = 1.5f, float gravity = 0.f);
	static void addGlow(cv::Mat &frame, const cv::Mat &light, double glow, double gain = 1.0);   // frame 8UC3, light 32FC3
	static cv::Vec3f hsv(float h, float s, float v);   // h 0..1 -> BGR 0..1
	static void glowLine(cv::Mat &light, cv::Point2f a, cv::Point2f b, cv::Vec3f c, float width, float core = 1.f);
	static void glowDot(cv::Mat &light, cv::Point2f p, cv::Vec3f c, float radius);
	// eye axis of a person: center between the eyes, unit = eye distance, angle of the axis (rad)
	static void eyeFrame(const Person &p, cv::Point2f &center, float &unit, float &angle);
	static cv::Scalar sc(const cv::Vec3f &c, float k = 1.f) { return cv::Scalar(c[0] * k, c[1] * k, c[2] * k); }

	std::vector<Particle> particles;
	cv::RNG rng;

private:
	moDataStream *input_data;
	std::vector<Person> in_people;
	int in_age;
	int64 last_tick;
	double time_s;
};

#endif
