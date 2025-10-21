
#include <assert.h>
#include "moDUMMYModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(DUMMY, "native", "DUMMY Description");

moDUMMYModule::moDUMMYModule() : moImageFilterModule(){

	MODULE_INIT();

	// declare properties her, e.g:
	// this->properties["size"] = new moProperty(1.);
}

moDUMMYModule::~moDUMMYModule() {
}

void moDUMMYModule::applyFilter() {
	// Add your filter code here
}


