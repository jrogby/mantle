
#ifndef MO_DUMMY_MODULE_H
#define MO_DUMMY_MODULE_H

#include "moImageFilterModule.h"

class moDUMMYModule : public moImageFilterModule{
public:
	moDUMMYModule();
	virtual ~moDUMMYModule();
	
protected:
	void applyFilter();

	MODULE_INTERNALS();
};

#endif

