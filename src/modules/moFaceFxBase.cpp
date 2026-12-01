/*
 * Shared base for the face/gaze visual effect modules.
 * See moFaceFxBase.h.
 */

#include <cmath>
#include "moFaceFxBase.h"
#include "../moLog.h"

moFaceFxBase::moFaceFxBase() : moImageFilterModule(), rng(0x5eed) {
	this->input_data = NULL;
	this->in_age = 1000;
	this->last_tick = 0;
	this->time_s = 0;
	this->declareInput(1, &this->input_data, new moDataStreamInfo(
			"faces", "face,gaze", "Face or gaze data: FaceDetector/MultiPersonTracker 'faces' or EyeTracker/EyeTracker2 'gaze'"));
	this->setInputType(0, "cv::Mat");
	if ( this->input_infos.count(0) )
		this->input_infos[0]->setDescription("Camera image (3-channel BGR or grayscale, 8-bit): connect the tracker's 'source' output for an unmarked picture");
	if ( this->output_infos.count(0) )
		this->output_infos[0]->setDescription("Effect image (3-channel BGR)");
	// rendering is heavy-ish: run next to the trackers by default
	this->property("use_thread").set(true);
}

moFaceFxBase::~moFaceFxBase() {
}

void moFaceFxBase::stop() {
	moImageFilterModule::stop();
	this->particles.clear();
	this->last_tick = 0;
}

static double num(moDataGenericContainer *c, const char *k, double def = 0) {
	return c->hasProperty(k) ? c->properties[k]->asDouble() : def;
}

void moFaceFxBase::notifyData(moDataStream *input) {
	if ( input == NULL || input != this->input_data ) {
		moImageFilterModule::notifyData(input);
		return;
	}
	// copy now: the producer reuses its list next frame (called under our module lock)
	std::vector<Person> people;
	input->lock();
	moDataGenericList *list = static_cast<moDataGenericList *>(input->getData());
	if ( list ) {
		for ( size_t i = 0; i < list->size(); i++ ) {
			moDataGenericContainer *c = (*list)[i];
			if ( !c->hasProperty("face_x") || !c->hasProperty("width") )
				continue;
			Person p;
			// stored normalized; scaled to pixels in applyFilter
			p.id = (int) num(c, "id");
			p.box = cv::Rect2f((float) num(c, "face_x"), (float) num(c, "face_y"), (float) num(c, "width"), (float) num(c, "height"));
			p.has_eyes = c->hasProperty("left_eye_x") && c->hasProperty("right_eye_x");
			p.eye[0] = cv::Point2f((float) num(c, "left_eye_x"), (float) num(c, "left_eye_y"));
			p.eye[1] = cv::Point2f((float) num(c, "right_eye_x"), (float) num(c, "right_eye_y"));
			p.has_nose = c->hasProperty("nose_x");
			p.nose = cv::Point2f((float) num(c, "nose_x"), (float) num(c, "nose_y"));
			p.has_mouth = c->hasProperty("mouth_left_x");
			p.mouth[0] = cv::Point2f((float) num(c, "mouth_left_x"), (float) num(c, "mouth_left_y"));
			p.mouth[1] = cv::Point2f((float) num(c, "mouth_right_x"), (float) num(c, "mouth_right_y"));
			p.has_gaze = c->hasProperty("gaze_x") && c->hasProperty("yaw");
			p.gaze = cv::Point2f((float) num(c, "gaze_x", 0.5), (float) num(c, "gaze_y", 0.5));
			p.yaw = num(c, "yaw");
			p.pitch = num(c, "pitch");
			p.blink = c->hasProperty("blink") && c->properties["blink"]->asBool();
			if ( c->hasProperty("left_open") )
				p.openness = 0.5 * (num(c, "left_open") + num(c, "right_open"));
			people.push_back(p);
		}
	}
	input->unlock();
	this->in_people.swap(people);
	this->in_age = 0;
}

void moFaceFxBase::applyFilter(cv::Mat &image) {
	cv::Mat frame;
	if ( image.channels() == 1 )
		cv::cvtColor(image, frame, cv::COLOR_GRAY2BGR);
	else
		frame = image.clone();

	// people from the data input (written by notifyData under our module lock)
	this->lock();
	std::vector<Person> people = this->in_people;
	bool fresh = this->in_age++ < 15;   // drop data that stopped arriving
	this->unlock();
	if ( !fresh )
		people.clear();
	float W = (float) frame.cols, H = (float) frame.rows;
	for ( size_t i = 0; i < people.size(); i++ ) {
		Person &p = people[i];
		p.box = cv::Rect2f(p.box.x * W, p.box.y * H, p.box.width * W, p.box.height * H);
		for ( int k = 0; k < 2; k++ )
			p.eye[k] = cv::Point2f(p.eye[k].x * W, p.eye[k].y * H);
		p.nose = cv::Point2f(p.nose.x * W, p.nose.y * H);
		for ( int k = 0; k < 2; k++ )
			p.mouth[k] = cv::Point2f(p.mouth[k].x * W, p.mouth[k].y * H);
	}

	int64 now = cv::getTickCount();
	double dt = this->last_tick ? (now - this->last_tick) / cv::getTickFrequency() : 1.0 / 30;
	dt = std::min(0.1, std::max(0.001, dt));
	this->last_tick = now;
	this->time_s += dt;

	this->render(frame, people, dt, this->time_s);
	*this->output_buffer = frame;
}

// ---------------------------------------------------------------- helpers

void moFaceFxBase::emit(cv::Point2f p, cv::Point2f v, float life, float size, cv::Vec3f color, float drag, float gravity) {
	if ( this->particles.size() > 4000 )
		return;
	Particle q;
	q.p = p; q.v = v; q.life = q.max_life = life; q.size = size; q.color = color;
	q.drag = drag; q.gravity = gravity;
	this->particles.push_back(q);
}

void moFaceFxBase::updateParticles(double dt) {
	size_t j = 0;
	for ( size_t i = 0; i < this->particles.size(); i++ ) {
		Particle q = this->particles[i];
		q.life -= (float) dt;
		if ( q.life <= 0 )
			continue;
		float k = std::exp(-q.drag * (float) dt);
		q.v *= k;
		q.v.y += q.gravity * (float) dt;
		q.p += q.v * (float) dt;
		this->particles[j++] = q;
	}
	this->particles.resize(j);
}

void moFaceFxBase::drawParticles(cv::Mat &light, float streak) {
	for ( size_t i = 0; i < this->particles.size(); i++ ) {
		const Particle &q = this->particles[i];
		float a = q.life / q.max_life;
		float e = a * a * (3 - 2 * a);   // smooth fade
		cv::Point2f tail = q.p - q.v * (0.025f * streak);
		int th = std::max(1, (int) std::lround(q.size * (0.4f + 0.6f * a)));
		cv::line(light, tail, q.p, sc(q.color, e), th, cv::LINE_AA);
	}
}

cv::Vec3f moFaceFxBase::hsv(float h, float s, float v) {
	h = h - std::floor(h);
	float r = std::fabs(h * 6 - 3) - 1, g = 2 - std::fabs(h * 6 - 2), b = 2 - std::fabs(h * 6 - 4);
	r = std::min(1.f, std::max(0.f, r)); g = std::min(1.f, std::max(0.f, g)); b = std::min(1.f, std::max(0.f, b));
	return cv::Vec3f(v * ((b - 1) * s + 1), v * ((g - 1) * s + 1), v * ((r - 1) * s + 1));
}

void moFaceFxBase::glowLine(cv::Mat &light, cv::Point2f a, cv::Point2f b, cv::Vec3f c, float width, float core) {
	// wide soft halo, then a hot white-ish core: bloom in addGlow does the rest
	cv::line(light, a, b, sc(c, 0.35f), std::max(1, (int) (width * 2.2f)), cv::LINE_AA);
	cv::line(light, a, b, sc(c, 0.8f), std::max(1, (int) width), cv::LINE_AA);
	cv::Vec3f hot = c * 0.4f + cv::Vec3f(1, 1, 1) * 0.6f;
	cv::line(light, a, b, sc(hot, core), std::max(1, (int) (width * 0.35f)), cv::LINE_AA);
}

void moFaceFxBase::glowDot(cv::Mat &light, cv::Point2f p, cv::Vec3f c, float radius) {
	for ( int i = 3; i >= 1; i-- ) {
		float r = radius * i / 3.f;
		cv::circle(light, p, std::max(1, (int) r), sc(c, 0.25f + 0.25f * (3 - i)), cv::FILLED, cv::LINE_AA);
	}
}

void moFaceFxBase::eyeFrame(const Person &p, cv::Point2f &center, float &unit, float &angle) {
	if ( p.has_eyes ) {
		center = (p.eye[0] + p.eye[1]) * 0.5f;
		cv::Point2f d = p.eye[1] - p.eye[0];
		unit = std::max(4.f, (float) cv::norm(d));
		angle = std::atan2(d.y, d.x);
	} else {
		center = cv::Point2f(p.box.x + p.box.width / 2, p.box.y + p.box.height * 0.4f);
		unit = std::max(4.f, p.box.width * 0.42f);
		angle = 0;
	}
}

void moFaceFxBase::addGlow(cv::Mat &frame, const cv::Mat &light, double glow, double gain) {
	// bloom: blur the light layer at low resolution (fast), add it twice at two radii
	cv::Mat small, b1, b2, up1, up2;
	cv::resize(light, small, cv::Size(), 0.25, 0.25, cv::INTER_AREA);
	cv::GaussianBlur(small, b1, cv::Size(0, 0), 2.0);
	cv::GaussianBlur(small, b2, cv::Size(0, 0), 7.0);
	cv::resize(b1, up1, light.size(), 0, 0, cv::INTER_LINEAR);
	cv::resize(b2, up2, light.size(), 0, 0, cv::INTER_LINEAR);
	cv::Mat sum = light * gain + up1 * (glow * 1.2) + up2 * (glow * 1.6);
	cv::Mat f;
	frame.convertTo(f, CV_32FC3, 1.0 / 255);
	// screen-like add: bright stays bright without hard clipping to flat white
	cv::Mat out = f + sum - f.mul(sum) * 0.5;
	out.convertTo(frame, CV_8UC3, 255);
}
