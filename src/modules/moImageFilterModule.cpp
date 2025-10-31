
#include <assert.h>
#include "moImageFilterModule.h"
#include "../moLog.h"
#include "../moDataStream.h"

LOG_DECLARE("ImageFilter");

// Callback function for property changes - triggers reprocessing
static void imagefilter_property_changed(moProperty *property, void *userdata) {
	moImageFilterModule *module = static_cast<moImageFilterModule*>(userdata);
	// Trigger reprocessing by calling the module's public method
	module->requestUpdate();
}

moImageFilterModule::moImageFilterModule() :
	moModule(MO_MODULE_OUTPUT|MO_MODULE_INPUT)
{
	this->input = NULL;
	this->output = new moDataStream("cv::Mat");
	this->output_dispatcher = this->output;
	this->output_buffer = NULL;

	// declare input/output
	this->declareInput(0, &this->input, new moDataStreamInfo(
			"image", "cv::Mat", "Input image stream"));
	this->declareOutput(0, &this->output,  new moDataStreamInfo(
			"image", "cv::Mat", "Output image stream"));
}

moImageFilterModule::~moImageFilterModule() {
	delete this->output;
	if ( this->output_buffer != NULL )
		delete this->output_buffer;
}

void moImageFilterModule::stop() {
	moModule::stop();
	if ( this->output_buffer != NULL ) {
		delete this->output_buffer;
		this->output_buffer = NULL;
	}
}

void moImageFilterModule::notifyData(moDataStream *input) {
	// ensure that input data is cv::Mat
	assert( input != NULL );
	assert( input == this->input );
	assert( input->getFormat() == "cv::Mat" );

	cv::Mat* src = static_cast<cv::Mat*>(this->input->getData());

	// Reallocate if needed (size or type changed)
	if ( this->needBufferAllocation() ) {
		input->lock();
		this->allocateBuffers();
		input->unlock();
	}

	this->notifyUpdate();
}

bool moImageFilterModule::needBufferAllocation() {
	return (this->output_buffer == NULL) ? true : false;
}

void moImageFilterModule::allocateBuffers() {
	cv::Mat* src = static_cast<cv::Mat*>(this->input->getData());
	if ( src == NULL || src->empty() )
		return;
	LOGM(MO_DEBUG, "Allocating output buffer for image filter");
	if ( this->output_buffer != NULL )
		delete this->output_buffer;
	this->output_buffer = new cv::Mat(src->size(), src->type());
}

void moImageFilterModule::addFilterParameter(const std::string &name) {
	// Add a callback to the named property to trigger reprocessing
	if ( this->properties.find(name) != this->properties.end() ) {
		this->properties[name]->addCallback(imagefilter_property_changed, this);
	}
}

void moImageFilterModule::setInputType(int n, const std::string &type) {
	if ( n == 0 && this->input != NULL )
		this->input->setFormat(type);
}

void moImageFilterModule::setOutputType(int n, const std::string &type) {
	if ( n == 0 && this->output != NULL )
		this->output->setFormat(type);
}

void moImageFilterModule::requestUpdate() {
	// Public method to trigger reprocessing
	// This is called when properties change
	this->notifyUpdate();
}

void moImageFilterModule::update() {
	cv::Mat src_copy;

	if ( this->input == NULL )
		return;

	this->input->lock();

	// don't pass data to filter if source is NULL
	if ( this->input->getData() != NULL ) {
		// duplicate the image, and release as fast as we can the input lock.
		cv::Mat* src = static_cast<cv::Mat*>(this->input->getData());
		src_copy = src->clone();
		this->input->unlock();

		// apply the filter (writes result to output_buffer)
		this->applyFilter(src_copy);

		// push the filtered data
		this->output_dispatcher->push(this->output_buffer);
	} else {
		this->input->unlock();
	}

}

//
// ImageFilter that handle cv::Mat with different channel counts
//
moImageFilterModule8::moImageFilterModule8() : moImageFilterModule() {
	this->output8 = new moDataStream("cv::Mat");
	this->setInputType(0, "cv::Mat");
	this->declareOutput(1, &this->output8,  new moDataStreamInfo(
			"image8", "cv::Mat", "Output image stream (1 channel)"));
}

moImageFilterModule8::~moImageFilterModule8() {
	delete this->output8;
}

void moImageFilterModule8::allocateBuffers() {
	moImageFilterModule::allocateBuffers();
	if ( this->output_buffer == NULL )
		return;

	// if we are using a grayscale image (1 channel)
	// move the data to another output port
	if ( this->output_buffer->channels() == 1 )
		this->output_dispatcher = this->output8;
	else
		this->output_dispatcher = this->output;
}

bool moImageFilterModule8::needBufferAllocation() {
	cv::Mat* src = static_cast<cv::Mat*>(this->input->getData());
	if ( moImageFilterModule::needBufferAllocation() )
		return true;
	if ( src == NULL || src->empty() )
		return false;
	if ( this->output_buffer->channels() != src->channels() )
		return true;
	return false;
}

