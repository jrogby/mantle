
#ifndef MO_JUSTIFY_MODULE_H
#define MO_JUSTIFY_MODULE_H

#include "../moModule.h"

class moJustifyModule : public moModule{
public:
	moJustifyModule();
	virtual ~moJustifyModule();

	virtual void notifyData(moDataStream *input);

	void update();

private:
	moDataStream *input;
	moDataStream *output;
	moDataGenericList blobs;

	MODULE_INTERNALS();
};

#endif

