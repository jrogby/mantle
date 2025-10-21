
#ifndef MO_DAEMON_H
#define MO_DAEMON_H

class moDaemon {
public:
	static void init();
	static bool detach(std::string pidfilename);
	static void cleanup();
};

#endif
