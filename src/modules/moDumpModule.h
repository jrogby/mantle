
#ifndef MO_DUMP_MODULE_H
#define MO_DUMP_MODULE_H

#include "../moModule.h"

class moDataStream;

class moDumpModule : public moModule {
public:
	moDumpModule(); 
	virtual ~moDumpModule();

	virtual void notifyData(moDataStream *stream);
	void update();

private:
	moDataStream *stream;
	MODULE_INTERNALS();
};


#endif

