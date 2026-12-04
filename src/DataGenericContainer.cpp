
#include "DataGenericContainer.h"
#include "Property.h"

namespace movid {

DataGenericContainer::DataGenericContainer() {
}

DataGenericContainer::~DataGenericContainer() {
	std::map<std::string, Property*>::iterator it;
	for ( it = this->properties.begin(); it != this->properties.end(); it++ )
		delete (it->second);
	this->properties.clear();
}


DataGenericContainer* DataGenericContainer::clone(){
	std::map<std::string, Property*>::iterator it;
    DataGenericContainer* clone = new DataGenericContainer();
    for ( it = this->properties.begin(); it != this->properties.end(); it++ )
		clone->properties[it->first] = new Property(it->second->asString());
    return clone;
}

bool DataGenericContainer::hasProperty(const std::string &name) {
	std::map<std::string, Property*>::iterator it;
	it = this->properties.find(name);
	return it == this->properties.end() ? false : true;
}

}  // namespace movid
