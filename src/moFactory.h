
#pragma once

#include <vector>
#include <map>
#include <string>

#include "moModule.h"

typedef moModule *(*moFactoryCreateCallback)();

class moFactory {
public:
	~moFactory();

	static moFactory *getInstance();
	static void init();
	static void cleanup();

	void registerModule(const std::string &name, moFactoryCreateCallback callback);

	moModule *create(const std::string &name);
	std::vector<std::string> list();

protected:
	moFactory();

	std::map<std::string, moFactoryCreateCallback> database;
};
