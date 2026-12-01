
#include <sstream>
#include <assert.h>

#include "moOpenCVCompat.h" // OpenCV 5.x headers

#include "moImageDisplayModule.h"
#include "../moDataStream.h"
#include "../moLog.h"
#include "moWindowSize.h"

MODULE_DECLARE(ImageDisplay, "native", "Shows the incoming image in a native desktop window named by 'name'. Accepts any image; intended for local debugging on the machine running Movid.");

static unsigned int _count = 0;

moImageDisplayModule::moImageDisplayModule() : moModule(MO_MODULE_INPUT) {

	MODULE_INIT();

	this->input = NULL;
	this->img = NULL;

	// declare inputs
	this->declareInput(0, &this->input, new moDataStreamInfo(
			"image", "cv::Mat", "Any image to show in the window"));

	// declare properties
	std::ostringstream oss;
	oss << "Movid" << (_count++);
	this->properties["name"] = new moProperty(oss.str(), "Title of the display window");
}

moImageDisplayModule::~moImageDisplayModule(){
	if ( this->img != NULL )
		delete this->img; this->img = NULL;
}

void moImageDisplayModule::stop() {
	moModule::stop();
	if ( !this->window_name.empty() )
		cv::destroyWindow(this->window_name);
	this->window_name.clear();
}

void moImageDisplayModule::notifyData(moDataStream *input) {
	// ensure that input data is IfiImage
	assert( input != NULL );
	assert( input == this->input );
	assert( input->getFormat() == "cv::Mat" || input->getFormat() == "cv::Mat" );


	// out input have been updated !
	this->input->lock();
	if ( this->img != NULL ) {
		delete this->img; this->img = NULL;
		this->img = NULL;
	}
	if ( this->input->getData() != NULL )
		this->img = new cv::Mat(static_cast<cv::Mat*>(this->input->getData())->clone());
	this->input->unlock();

	this->notifyUpdate();
}

void moImageDisplayModule::update() {
	cv::Mat frame;
	this->input->lock();
	if ( this->img != NULL && !this->img->empty() )
		frame = *this->img;   // shared header; notifyData replaces, never writes into it
	this->input->unlock();
	if ( frame.empty() )
		return;

	std::string name = this->property("name").asString();
	// resizable window; we letterbox ourselves so the frame stays centered
	// and keeps its aspect when the window is resized or maximized
	if ( name != this->window_name ) {
		if ( !this->window_name.empty() )
			cv::destroyWindow(this->window_name);
		cv::namedWindow(name, cv::WINDOW_NORMAL | cv::WINDOW_FREERATIO);
		cv::resizeWindow(name, frame.cols, frame.rows);
		this->window_name = name;
	}

	// OpenCV (Cocoa) scales the image to fit the window but anchors it at the
	// bottom-left; giving it a canvas with exactly the window's aspect makes it
	// fill the window, so our own black bars do the centering.
	cv::Rect wr(0, 0, 0, 0);
	if ( !moGetWindowContentSize(name, wr.width, wr.height) ) {
		cv::imshow(name, frame);
		return;
	}
	double s = std::min((double) wr.width / frame.cols, (double) wr.height / frame.rows);
	// never downscale the frame itself: grow the canvas instead (keeps detail on HiDPI)
	double k = s < 1 ? 1 / s : 1;
	cv::Size canvas((int) std::lround(wr.width * k), (int) std::lround(wr.height * k));
	cv::Size fit((int) std::lround(frame.cols * s * k), (int) std::lround(frame.rows * s * k));
	if ( std::abs(canvas.width - fit.width) <= 1 && std::abs(canvas.height - fit.height) <= 1 ) {
		cv::imshow(name, frame);
		return;
	}
	cv::Mat out(canvas, frame.type(), cv::Scalar::all(0));
	cv::Mat roi = out(cv::Rect((canvas.width - fit.width) / 2, (canvas.height - fit.height) / 2, fit.width, fit.height));
	if ( fit == frame.size() )
		frame.copyTo(roi);
	else
		cv::resize(frame, roi, fit, 0, 0, cv::INTER_LINEAR);
	cv::imshow(name, out);
}

