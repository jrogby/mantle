
#pragma once

class moDaemon {
public:
	static void init();
	static bool detach(std::string pidfilename);
	static void cleanup();
};
