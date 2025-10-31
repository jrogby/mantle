
#ifndef MO_TUIO2_MODULE_H
#define MO_TUIO2_MODULE_H

#include <string>
#include <lo/lo.h>
#include "../moModule.h"
#include "../moOSC.h"

class moDataStream;

class moTuio2Module : public moModule {
public:
	moTuio2Module();
	virtual ~moTuio2Module();

	void notifyData(moDataStream *stream);
	void update();

	void start();
	void stop();

private:
	moDataStream *input;
	moOSC *osc;

	bool packBlob(lo_bundle bundle);
	bool packFiducial(lo_bundle bundle);
	int probe();

	int frame;

	MODULE_INTERNALS();
};

#endif

