
#include <assert.h>
#include "moMaskModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 5.x headers

MODULE_DECLARE(Mask, "native", "Masks the image with a mask loaded from 'filename': pixels are bitwise ANDed, so black areas of the mask become black. Mask must match the input's size and channels; set 'saveas' to save the current input frame (e.g. to paint a mask from it).");

void internal_saveas_cb(moProperty *prop, void *_inst) {
	moMaskModule *inst = static_cast<moMaskModule*> (_inst);
	inst->save_data = true;
}

void maskfileChangedCallback(moProperty *prop, void *_inst) {
	moMaskModule *inst = static_cast<moMaskModule*> (_inst);
	inst->reloadMask();
}


moMaskModule::moMaskModule() : moImageFilterModule(){

	MODULE_INIT();

	// declare properties
	this->properties["saveas"] = new moProperty("", "Save the current input frame to this file path");
	this->properties["saveas"]->addCallback(internal_saveas_cb, this);
	this->properties["filename"] = new moProperty("", "Path of the mask image file (black = masked out)");
	this->properties["filename"]->addCallback(maskfileChangedCallback, this);

	this->mask_buffer = NULL;
	this->save_data = false;
}

moMaskModule::~moMaskModule() {
	if (this->mask_buffer != NULL)
		delete this->mask_buffer;
}

void moMaskModule::applyFilter(cv::Mat &image) {
	assert( this->output_buffer != NULL );

	if ( image.empty() )
		return;

	if (this->save_data) {
		LOGM(MO_INFO, "saving current image as " << this->property("saveas").asString());
		cv::imwrite(this->property("saveas").asString().c_str(), image);
		this->save_data = false;
	}

	// do masking
	if (this->mask_buffer != NULL) {
		cv::bitwise_and(image, *this->mask_buffer, *this->output_buffer);
	} else {
		image.copyTo(*this->output_buffer);
	}
}

void moMaskModule::reloadMask() {
	if (this->mask_buffer != NULL) {
		delete this->mask_buffer;
		this->mask_buffer = NULL;
	}

	cv::Mat loaded = cv::imread(this->property("filename").asString().c_str());
	if ( loaded.empty() ) {
		LOGM(MO_ERROR, "could not load mask file: " << this->property("filename").asString());
		this->setError("unable to load mask file");
	}
	else {
		this->mask_buffer = new cv::Mat(loaded);
		this->notifyUpdate();
	}

}

