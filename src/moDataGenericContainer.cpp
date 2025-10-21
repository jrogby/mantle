
#include "moDataGenericContainer.h"
#include "moProperty.h"

moDataGenericContainer::moDataGenericContainer() {
}

moDataGenericContainer::~moDataGenericContainer() {
	std::map<std::string, moProperty*>::iterator it;
	for ( it = this->properties.begin(); it != this->properties.end(); it++ )
		delete (it->second);
	this->properties.clear();
}


moDataGenericContainer* moDataGenericContainer::clone(){
	std::map<std::string, moProperty*>::iterator it;
    moDataGenericContainer* clone = new moDataGenericContainer();
    for ( it = this->properties.begin(); it != this->properties.end(); it++ )
		clone->properties[it->first] = new moProperty(it->second->asString());
    return clone;
}

bool moDataGenericContainer::hasProperty(const std::string &name) {
	std::map<std::string, moProperty*>::iterator it;
	it = this->properties.find(name);
	return it == this->properties.end() ? false : true;
}

