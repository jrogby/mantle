#ifndef MO_VIDEO_WRITER_MODULE_H
#define MO_VIDEO_WRITER_MODULE_H

#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

#include "../moModule.h"
#include "moOpenCVCompat.h"

class moDataStream;

/*
 * VideoWriter: records the incoming image stream to a video file.
 * Encoding runs on its own thread; see moVideoWriterModule.cpp.
 */
class moVideoWriterModule : public moModule {
public:
	moVideoWriterModule();
	virtual ~moVideoWriterModule();

	virtual void start();
	virtual void stop();
	virtual void update();
	virtual void notifyData(moDataStream *stream);

	void recordChanged();

private:
	bool openWriter(const cv::Size &size);   // worker thread
	void closeWriter();                      // worker thread
	bool writeFrame(const cv::Mat &frame);   // worker thread
	void worker();
	void startRecording();
	void stopRecording();
	std::string expandFilename() const;
	void findAudioSource();
	void muxAudio();                         // worker thread, after closeWriter

	moDataStream *input;

	// writer state (worker thread only)
	FILE *pipe;                  // ffmpeg + VideoToolbox
	cv::VideoWriter *writer;     // OpenCV (AVFoundation / FFmpeg)
	cv::Size size;
	std::string path;
	std::string engine;

	// audio pass-through from a Video module (captured at the first frame)
	bool src_checked;
	std::string audio_src;
	double audio_offset;
	double src_fps;
	bool src_loop;

	// frame queue
	std::thread thread;
	std::mutex mtx;
	std::condition_variable cv;
	std::deque<cv::Mat> queue;
	bool running;
	bool recording;
	long frames_written;
	long frames_dropped;

	MODULE_INTERNALS();
};

#endif
