
#ifndef MO_TUIO_MODULE_H
#define MO_TUIO_MODULE_H

#include <string>
#include "../moModule.h"
#include "../moOSC.h"

class moDataStream;

class moTuioModule : public moModule {
public:
	moTuioModule();
	virtual ~moTuioModule();

	void notifyData(moDataStream *stream);
	void update();

	void start();
	void stop();

private:
	moDataStream *input;
	moOSC *osc;
	int fseq;
	int type;

	MODULE_INTERNALS();
};

#endif


