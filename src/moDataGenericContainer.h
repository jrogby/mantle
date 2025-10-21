
#ifndef MO_DATASTRUCT_H
#define MO_DATASTRUCT_H

#include <string>
#include <map>
#include <vector>

class moProperty;

class moDataGenericContainer {
public:
	moDataGenericContainer();
	virtual ~moDataGenericContainer();

	bool hasProperty(const std::string &name);

	std::map<std::string, moProperty*> properties;

    moDataGenericContainer* clone();

};

typedef std::vector<moDataGenericContainer *> moDataGenericList;

#endif

