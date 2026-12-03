/*
 * VideoWriter: records the incoming image stream to a video file.
 *
 * Encoders ('encoder' property):
 *   videotoolbox  frames are piped to ffmpeg using the VideoToolbox hardware
 *                 encoders (h264_videotoolbox / hevc_videotoolbox /
 *                 prores_videotoolbox). Bitrate is honoured. Needs ffmpeg.
 *   avfoundation  OpenCV's AVFoundation writer (AVAssetWriter, also hardware
 *                 encoded on Apple silicon). H.264 / HEVC only.
 *   software      OpenCV's FFmpeg writer (CPU), portable fallback.
 * If the chosen encoder cannot be opened the next one in that order is tried.
 *
 * Frames are copied into a small queue and encoded on a worker thread, so the
 * pipeline never waits for the encoder; when the queue is full, frames are
 * dropped (and counted). The output size is fixed by the first frame (rounded
 * down to even); later frames of another size are resized to it.
 *
 * 'filename' is passed through strftime, so the default writes a new
 * timestamped file per recording.
 *
 * Sound: when the pipeline plays a video file (Video module) that has an audio
 * track and 'audio' is on (default), the recording gets that sound: once the
 * file is closed, ffmpeg muxes the source's audio, starting at the position
 * the video was at when recording began, into it (video copied, audio AAC).
 * With 'fps' set to 0 the source frame rate is used, which keeps picture and
 * sound in sync; for a file source frames are never dropped (the pipeline
 * waits for the encoder instead). Toggling 'record' while running closes the
 * file and starts a new one.
 */

#include <cassert>
#include <csignal>
#include <sstream>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>

#include "moVideoWriterModule.h"
#include "../moDataStream.h"
#include "../moLog.h"
#include "../moPipeline.h"
#include "moVideoModule.h"

MODULE_DECLARE(VideoWriter, "native", "Records the incoming image to a video file (H.264, HEVC or ProRes). Uses the Apple VideoToolbox hardware encoders via ffmpeg, or AVFoundation; encoding runs on its own thread so the pipeline is not slowed down.");

static void recordChangedCallback(moProperty *prop, void *inst) {
	static_cast<moVideoWriterModule*>(inst)->recordChanged();
}

moVideoWriterModule::moVideoWriterModule() : moModule(MO_MODULE_INPUT) {

	MODULE_INIT();

	this->input = NULL;
	this->pipe = NULL;
	this->writer = NULL;
	this->running = false;
	this->recording = false;
	this->frames_written = 0;
	this->frames_dropped = 0;
	this->src_checked = false;
	this->audio_offset = 0;
	this->src_fps = 0;
	this->src_loop = false;

	this->declareInput(0, &this->input, new moDataStreamInfo(
			"image", "cv::Mat", "Image to record (color or grayscale)"));

	this->properties["filename"] = new moProperty("recordings/movid-%Y%m%d-%H%M%S.mp4",
			"Output file; strftime codes (%Y%m%d-%H%M%S...) are expanded when a recording starts. Use .mov for ProRes");
	this->properties["record"] = new moProperty(true, "Record while the pipeline runs; toggling it while running starts a new file");
	this->properties["record"]->addCallback(recordChangedCallback, this);
	this->properties["encoder"] = new moProperty("videotoolbox",
			"videotoolbox = ffmpeg + Apple hardware encoder, avfoundation = AVAssetWriter (hardware), software = OpenCV FFmpeg (CPU)");
	this->properties["encoder"]->setChoices("videotoolbox;avfoundation;software");
	this->properties["codec"] = new moProperty("h264", "Video codec (prores: videotoolbox encoder only)");
	this->properties["codec"]->setChoices("h264;hevc;prores");
	this->properties["fps"] = new moProperty(0.0, "Frame rate written to the file; 0 = the source video's rate (30 for cameras)");
	this->properties["fps"]->setMin(0);
	this->properties["fps"]->setMax(240);
	this->properties["bitrate"] = new moProperty(12000, "Target bitrate in kbit/s (videotoolbox encoder)");
	this->properties["bitrate"]->setMin(500);
	this->properties["bitrate"]->setMax(200000);
	this->properties["audio"] = new moProperty(true,
			"Copy the sound of the source video file (Video module) into the recording");
	this->properties["queue"] = new moProperty(8, "Max frames waiting for the encoder before frames are dropped");
	this->properties["queue"]->setMin(1);
	this->properties["queue"]->setMax(120);
}

moVideoWriterModule::~moVideoWriterModule() {
	this->stopRecording();
}

void moVideoWriterModule::start() {
	moModule::start();
	if ( this->property("record").asBool() )
		this->startRecording();
}

void moVideoWriterModule::stop() {
	this->stopRecording();
	moModule::stop();
}

void moVideoWriterModule::update() {
}

void moVideoWriterModule::recordChanged() {
	if ( !this->isStarted() )
		return;
	this->stopRecording();
	if ( this->property("record").asBool() )
		this->startRecording();
}

void moVideoWriterModule::startRecording() {
	if ( this->thread.joinable() )
		return;
	{
		std::lock_guard<std::mutex> lk(this->mtx);
		this->queue.clear();
		this->running = true;
		this->recording = true;
		this->frames_written = 0;
		this->frames_dropped = 0;
		this->src_checked = false;
		this->audio_src.clear();
	}
	this->thread = std::thread(&moVideoWriterModule::worker, this);
}

void moVideoWriterModule::stopRecording() {
	{
		std::lock_guard<std::mutex> lk(this->mtx);
		this->recording = false;
		this->running = false;
	}
	this->cv.notify_all();
	if ( this->thread.joinable() )
		this->thread.join();
}

void moVideoWriterModule::notifyData(moDataStream *input) {
	assert( input == this->input );
	{
		std::lock_guard<std::mutex> lk(this->mtx);
		if ( !this->recording )
			return;
	}
	if ( !this->src_checked ) {
		// main thread; the worker reads these only after this frame is queued
		this->findAudioSource();
		this->src_checked = true;
	}

	cv::Mat frame;
	this->input->lock();
	cv::Mat *src = static_cast<cv::Mat*>(this->input->getData());
	if ( src != NULL && !src->empty() )
		frame = src->clone();
	this->input->unlock();
	if ( frame.empty() )
		return;

	size_t max = (size_t) std::max(1, (int) this->property("queue").asInteger());
	{
		std::unique_lock<std::mutex> lk(this->mtx);
		if ( this->src_fps > 0 ) {
			// file source: nothing is lost by waiting, and a dropped frame
			// would put the copied sound out of sync
			this->cv.wait(lk, [&] { return !this->recording || this->queue.size() < max; });
		}
		if ( !this->recording )
			return;
		if ( this->queue.size() >= max ) {
			this->frames_dropped++;
			return;
		}
		this->queue.push_back(frame);
	}
	this->cv.notify_one();
}

void moVideoWriterModule::worker() {
	bool failed = false;
	for (;;) {
		cv::Mat frame;
		{
			std::unique_lock<std::mutex> lk(this->mtx);
			this->cv.wait(lk, [this] { return !this->running || !this->queue.empty(); });
			if ( this->queue.empty() )
				break;   // stopped and drained
			frame = this->queue.front();
			this->queue.pop_front();
		}
		this->cv.notify_all();   // room in the queue
		if ( failed )
			continue;
		if ( this->pipe == NULL && this->writer == NULL ) {
			cv::Size sz(frame.cols & ~1, frame.rows & ~1);
			if ( sz.width < 2 || sz.height < 2 || !this->openWriter(sz) ) {
				failed = true;
				std::lock_guard<std::mutex> lk(this->mtx);
				this->recording = false;
				this->queue.clear();
				continue;
			}
		}
		if ( !this->writeFrame(frame) ) {
			LOGM(MO_ERROR, "write failed, recording stopped: " << this->path);
			this->setError("Video write failed");
			failed = true;
			std::lock_guard<std::mutex> lk(this->mtx);
			this->recording = false;
			this->queue.clear();
			continue;
		}
		this->frames_written++;
	}
	bool had = this->frames_written > 0;
	this->closeWriter();
	if ( had && !failed )
		this->muxAudio();
}

// The Video module feeding this pipeline, if any: its file, the position the
// recording starts at and its frame rate.
void moVideoWriterModule::findAudioSource() {
	this->audio_src.clear();
	this->src_fps = 0;
	moPipeline *pipeline = dynamic_cast<moPipeline*>(this->owner);
	if ( pipeline == NULL )
		return;
	for ( unsigned int i = 0; i < pipeline->size(); i++ ) {
		moVideoModule *v = dynamic_cast<moVideoModule*>(pipeline->getModule(i));
		if ( v == NULL || v->playingFile().empty() )
			continue;
		this->src_fps = v->sourceFps();
		this->src_loop = v->property("loop").asBool();
		if ( this->property("audio").asBool() ) {
			this->audio_src = v->playingFile();
			this->audio_offset = std::max(0.0, v->positionSeconds());
		}
		return;
	}
}

static std::string findFfmpeg();
static std::string shellQuote(const std::string &s);

static bool hasAudio(const std::string &ffmpeg, const std::string &file) {
	std::string probe = ffmpeg.substr(0, ffmpeg.rfind('/') + 1) + "ffprobe";
	if ( access(probe.c_str(), X_OK) != 0 )
		return true;   // cannot tell: let the optional map in muxAudio decide
	std::string cmd = probe + " -v error -select_streams a -show_entries stream=index -of csv=p=0 "
		+ shellQuote(file) + " 2>/dev/null";
	FILE *p = popen(cmd.c_str(), "r");
	if ( p == NULL )
		return true;
	char buf[64];
	bool any = fgets(buf, sizeof(buf), p) != NULL;
	pclose(p);
	return any;
}

void moVideoWriterModule::muxAudio() {
	if ( this->audio_src.empty() || this->path.empty() )
		return;
	std::string ffmpeg = findFfmpeg();
	if ( ffmpeg.empty() ) {
		LOGM(MO_WARNING, "recording has no sound: adding audio needs ffmpeg (brew install ffmpeg)");
		return;
	}
	if ( !hasAudio(ffmpeg, this->audio_src) )
		return;   // silent source

	size_t dot = this->path.rfind('.');
	size_t slash = this->path.rfind('/');
	std::string tmp = (dot != std::string::npos && (slash == std::string::npos || dot > slash))
		? this->path.substr(0, dot) + ".with-audio" + this->path.substr(dot)
		: this->path + ".with-audio.mp4";

	std::ostringstream cmd;
	cmd << ffmpeg << " -hide_banner -loglevel error -nostdin -y"
	    << " -i " << shellQuote(this->path);
	if ( this->src_loop )
		cmd << " -stream_loop -1";
	cmd << " -ss " << this->audio_offset << " -i " << shellQuote(this->audio_src)
	    << " -map 0:v:0 -map '1:a:0?' -c:v copy -c:a aac -b:a 192k -shortest"
	    << " " << shellQuote(tmp);
	int rc = system(cmd.str().c_str());
	if ( rc != 0 ) {
		unlink(tmp.c_str());
		LOGM(MO_WARNING, "unable to add sound from " << this->audio_src << " (ffmpeg status " << rc << ")");
		return;
	}
	if ( rename(tmp.c_str(), this->path.c_str()) != 0 ) {
		unlink(tmp.c_str());
		LOGM(MO_WARNING, "unable to replace " << this->path << " with the version with sound");
		return;
	}
	LOGM(MO_INFO, "added sound from " << this->audio_src << " (from " << this->audio_offset << " s) to " << this->path);
}

std::string moVideoWriterModule::expandFilename() const {
	std::string fmt = const_cast<moVideoWriterModule*>(this)->property("filename").asString();
	if ( fmt.empty() )
		fmt = "recordings/movid-%Y%m%d-%H%M%S.mp4";
	char buf[1024];
	time_t now = time(NULL);
	struct tm tmv;
	localtime_r(&now, &tmv);
	if ( strftime(buf, sizeof(buf), fmt.c_str(), &tmv) == 0 )
		return fmt;
	return buf;
}

static void makeParentDirs(const std::string &path) {
	for ( size_t i = 1; i < path.size(); i++ ) {
		if ( path[i] == '/' )
			mkdir(path.substr(0, i).c_str(), 0755);
	}
}

static std::string shellQuote(const std::string &s) {
	std::string out = "'";
	for ( char c : s ) {
		if ( c == '\'' )
			out += "'\\''";
		else
			out += c;
	}
	return out + "'";
}

static std::string findFfmpeg() {
	const char *candidates[] = { "/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg", "/usr/bin/ffmpeg" };
	for ( const char *c : candidates ) {
		if ( access(c, X_OK) == 0 )
			return c;
	}
	return "";
}

bool moVideoWriterModule::openWriter(const cv::Size &sz) {
	this->size = sz;
	this->path = this->expandFilename();
	makeParentDirs(this->path);

	std::string encoder = this->property("encoder").asString();
	std::string codec = this->property("codec").asString();
	double fps = this->property("fps").asDouble();
	if ( fps <= 0 )
		fps = this->src_fps > 0 && this->src_fps <= 240 ? this->src_fps : 30;
	int bitrate = (int) this->property("bitrate").asInteger();

	// try the chosen encoder first, then the others
	std::vector<std::string> order;
	order.push_back(encoder);
	for ( const char *e : { "videotoolbox", "avfoundation", "software" } ) {
		if ( encoder != e )
			order.push_back(e);
	}

	for ( const std::string &e : order ) {
		if ( e == "videotoolbox" ) {
			std::string ffmpeg = findFfmpeg();
			if ( ffmpeg.empty() ) {
				LOGM(MO_WARNING, "videotoolbox encoder needs ffmpeg (brew install ffmpeg)");
				continue;
			}
			std::string vcodec = codec == "hevc" ? "hevc_videotoolbox"
				: codec == "prores" ? "prores_videotoolbox" : "h264_videotoolbox";
			std::ostringstream cmd;
			cmd << ffmpeg << " -hide_banner -loglevel error -nostdin -y"
			    << " -f rawvideo -pix_fmt bgr24 -s " << sz.width << "x" << sz.height
			    << " -r " << fps << " -i -"
			    << " -c:v " << vcodec;
			if ( codec == "prores" )
				cmd << " -profile:v standard";
			else
				cmd << " -b:v " << bitrate << "k -pix_fmt yuv420p -realtime 1";
			if ( codec == "hevc" )
				cmd << " -tag:v hvc1";   // QuickTime-playable HEVC
			cmd << " " << shellQuote(this->path);
			// a dead ffmpeg must give EPIPE on write, not kill the process
			signal(SIGPIPE, SIG_IGN);
			this->pipe = popen(cmd.str().c_str(), "w");
			if ( this->pipe == NULL ) {
				LOGM(MO_WARNING, "unable to start ffmpeg: " << cmd.str());
				continue;
			}
			this->engine = "ffmpeg " + vcodec;
		} else {
			if ( codec == "prores" ) {
				LOGM(MO_WARNING, "prores is only supported by the videotoolbox encoder");
				continue;
			}
			int api = e == "avfoundation" ? cv::CAP_AVFOUNDATION : cv::CAP_FFMPEG;
			std::vector<std::string> fourccs;
			if ( codec == "hevc" )
				fourccs = { "hvc1", "hev1" };
			else
				fourccs = { "avc1", "mp4v" };
			for ( const std::string &f : fourccs ) {
				cv::VideoWriter *w = new cv::VideoWriter();
				bool ok = false;
				try {
					ok = w->open(this->path, api, cv::VideoWriter::fourcc(f[0], f[1], f[2], f[3]), fps, sz, true);
				} catch ( std::exception &ex ) {
					LOGM(MO_WARNING, e << " writer: " << ex.what());
				}
				if ( ok ) {
					this->writer = w;
					this->engine = (e == "avfoundation" ? "AVFoundation " : "OpenCV FFmpeg ") + f;
					break;
				}
				delete w;
			}
			if ( this->writer == NULL ) {
				LOGM(MO_WARNING, "unable to open " << e << " writer for " << this->path);
				continue;
			}
		}
		if ( e != encoder )
			LOGM(MO_WARNING, encoder << " encoder unavailable, using " << this->engine);
		LOGM(MO_INFO, "recording " << sz.width << "x" << sz.height << " @ " << fps
				<< " fps to " << this->path << " (" << this->engine << ")");
		return true;
	}

	LOGM(MO_ERROR, "no video encoder could be opened for " << this->path);
	this->setError("Unable to open video writer");
	return false;
}

bool moVideoWriterModule::writeFrame(const cv::Mat &in) {
	cv::Mat frame = in;
	if ( frame.depth() != CV_8U )
		frame.convertTo(frame, CV_8U, frame.depth() == CV_32F || frame.depth() == CV_64F ? 255.0 : 1.0);
	if ( frame.channels() == 1 )
		cv::cvtColor(frame, frame, cv::COLOR_GRAY2BGR);
	else if ( frame.channels() == 4 )
		cv::cvtColor(frame, frame, cv::COLOR_BGRA2BGR);
	if ( frame.size() != this->size ) {
		if ( frame.cols == this->size.width + 1 || frame.rows == this->size.height + 1 )
			frame = frame(cv::Rect(0, 0, this->size.width, this->size.height));
		else
			cv::resize(frame, frame, this->size, 0, 0, cv::INTER_AREA);
	}
	if ( !frame.isContinuous() )
		frame = frame.clone();

	if ( this->pipe != NULL ) {
		size_t n = frame.total() * frame.elemSize();
		return fwrite(frame.data, 1, n, this->pipe) == n;
	}
	if ( this->writer != NULL ) {
		this->writer->write(frame);
		return true;
	}
	return false;
}

void moVideoWriterModule::closeWriter() {
	bool had = this->pipe != NULL || this->writer != NULL;
	if ( this->pipe != NULL ) {
		int rc = pclose(this->pipe);   // waits for ffmpeg to finish the file
		this->pipe = NULL;
		if ( rc != 0 )
			LOGM(MO_WARNING, "ffmpeg exited with status " << rc << " for " << this->path);
	}
	if ( this->writer != NULL ) {
		this->writer->release();
		delete this->writer;
		this->writer = NULL;
	}
	if ( had )
		LOGM(MO_INFO, "recording closed: " << this->path << " (" << this->frames_written
				<< " frames, " << this->frames_dropped << " dropped)");
}
