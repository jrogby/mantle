#include <atomic>

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sstream>
#include "Property.h"
#include <mutex>

// Property values are read by module worker threads (use_thread) while the web UI
// sets them from the main thread; set() frees and reallocates the value.
static std::recursive_mutex g_property_mtx;
#define PROP_LOCK std::lock_guard<std::recursive_mutex> _plk(g_property_mtx)
#include "Utils.h"

namespace mantle {

#ifdef _WIN32
#define snprintf _snprintf
#endif

#define CASTEDGET(x) x value = *(static_cast<x *>(val));

#define AUTOCONVERT(typein, value)                                                 \
  switch(this->type) {                                                             \
    case MANTLE_PROPERTY_BOOL:                                                     \
      *(static_cast<bool *>(this->val)) = convertToBool(typein, &value);           \
      break;                                                                       \
    case MANTLE_PROPERTY_STRING:                                                   \
      *(static_cast<std::string *>(this->val)) = convertToString(typein, &value);  \
      break;                                                                       \
    case MANTLE_PROPERTY_INTEGER:                                                  \
      *(static_cast<int *>(this->val)) = convertToInteger(typein, &value);         \
      break;                                                                       \
    case MANTLE_PROPERTY_DOUBLE:                                                   \
      *(static_cast<double *>(this->val)) = convertToDouble(typein, &value);       \
      break;                                                                       \
    case MANTLE_PROPERTY_POINTLIST:                                                \
      *(static_cast<PointList *>(this->val)) = convertToPointList(typein, &value); \
      break;                                                                       \
    default:;                                                                      \
  }

static bool convertToBool(PropertyType type, void *val) {
  switch(type) {
    case MANTLE_PROPERTY_BOOL: {
      CASTEDGET(bool);
      return value;
    }

    case MANTLE_PROPERTY_STRING: {
      CASTEDGET(std::string);
      if(value == "True" || value == "true" || value == "TRUE" || value == "1") return true;
      return false;
    }

    case MANTLE_PROPERTY_INTEGER: {
      CASTEDGET(int);
      return value == 0 ? false : true;
    }

    case MANTLE_PROPERTY_DOUBLE: {
      CASTEDGET(double);
      return value == 0 ? false : true;
    }

    case MANTLE_PROPERTY_POINTLIST: {
      CASTEDGET(PointList);
      return !value.empty();
    }

    default:
      assert(0);
  }

  assert(0);
  return false;
}

static std::string convertToString(PropertyType type, void *val) {
  switch(type) {
    case MANTLE_PROPERTY_STRING: {
      CASTEDGET(std::string);
      return value;
    }

    case MANTLE_PROPERTY_BOOL: {
      CASTEDGET(bool);
      return value ? "true" : "false";
    }

    case MANTLE_PROPERTY_INTEGER: {
      char buffer[64];
      CASTEDGET(int);
      snprintf(buffer, sizeof(buffer), "%d", value);
      return buffer;
    }

    case MANTLE_PROPERTY_DOUBLE: {
      char buffer[64];
      CASTEDGET(double);
      snprintf(buffer, sizeof(buffer), "%f", value);
      return buffer;
    }

    case MANTLE_PROPERTY_POINTLIST: {
      std::ostringstream oss;
      PointList::iterator it;
      CASTEDGET(PointList);
      for(it = value.begin(); it != value.end(); it++) oss << (*it).x << "," << (*it).y << ";";
      return oss.str();
    }

    default:;
      assert(0);
  }

  assert(0);
  return "";
}

static double convertToDouble(PropertyType type, void *val) {
  switch(type) {
    case MANTLE_PROPERTY_STRING: {
      CASTEDGET(std::string);
      return atof(value.c_str());
    }

    case MANTLE_PROPERTY_BOOL: {
      CASTEDGET(bool);
      return value ? 1.0 : 0.0;
    }

    case MANTLE_PROPERTY_INTEGER: {
      CASTEDGET(int);
      return (double)value;
    }

    case MANTLE_PROPERTY_DOUBLE: {
      CASTEDGET(double);
      return value;
    }

    default:;
      assert(0);
  }

  assert(0);
  return 0.0;
}

static int convertToInteger(PropertyType type, void *val) {
  switch(type) {
    case MANTLE_PROPERTY_STRING: {
      CASTEDGET(std::string);
      return atoi(value.c_str());
    }

    case MANTLE_PROPERTY_BOOL: {
      CASTEDGET(bool);
      return value ? 1 : 0;
    }

    case MANTLE_PROPERTY_INTEGER: {
      CASTEDGET(int);
      return value;
    }

    case MANTLE_PROPERTY_DOUBLE: {
      CASTEDGET(double);
      return (int)value;
    }

    case MANTLE_PROPERTY_POINTLIST: {
      CASTEDGET(PointList);
      return value.size();
    }

    default:;
      assert(0);
  }

  assert(0);
  return 0;
}

static PointList convertToPointList(PropertyType type, void *val) {
  PointList output = PointList();
  switch(type) {
    case MANTLE_PROPERTY_STRING: {
      CASTEDGET(std::string);
      std::vector<std::string> points = Utils::tokenize(value, ";");
      std::vector<std::string>::iterator it;
      for(it = points.begin(); it != points.end(); it++) {
        std::vector<std::string> point = Utils::tokenize((*it), ",");
        Point p;

        // it's an error, not 2 points. just forget it.
        if(point.size() != 2) continue;

        // push the point into the list
        p.x = atof(point[0].c_str());
        p.y = atof(point[1].c_str());
        output.push_back(p);
      }

      return output;
    }

    case MANTLE_PROPERTY_POINTLIST: {
      CASTEDGET(PointList);
      return value;
    }

    // we can't do anything for other type.
    default:
      return output;
  }

  return output;
}

Property::Property(bool value, const std::string &description) {
  this->init(description);
  this->type = MANTLE_PROPERTY_BOOL;
  this->val = new bool();
  this->set(value);
}

Property::Property(const char *value, const std::string &description) {
  this->init(description);
  this->type = MANTLE_PROPERTY_STRING;
  this->val = new std::string();
  this->set(value);
}

Property::Property(std::string value, const std::string &description) {
  this->init(description);
  this->type = MANTLE_PROPERTY_STRING;
  this->val = new std::string();
  this->set(value);
}

Property::Property(int value, const std::string &description) {
  this->init(description);
  this->type = MANTLE_PROPERTY_INTEGER;
  this->val = new int();
  this->set(value);
}

Property::Property(double value, const std::string &description) {
  this->init(description);
  this->type = MANTLE_PROPERTY_DOUBLE;
  this->val = new double();
  this->set(value);
}

Property::Property(PointList value, const std::string &description) {
  this->init(description);
  this->type = MANTLE_PROPERTY_POINTLIST;
  this->val = new PointList();
  this->set(value);
}

void Property::setGroup(const std::string &g) { this->group = g; }

void Property::setInfo(const std::string &value) {
  bool ro = this->readonly;
  this->readonly = false;
  this->set(value);
  this->readonly = ro;
}

static std::atomic<int> g_order{0};

int Property::nextOrder() { return g_order++; }

void Property::init(const std::string &description) {
  this->order = g_order++;
  this->is_text = false;
  this->readonly = false;
  this->val = nullptr;
  this->val_min = 0;
  this->val_max = 0;
  this->val_choices = "";
  this->have_min = false;
  this->have_max = false;
  this->have_choices = false;
  this->callbacks = std::map<PropertyCallback, void *>();
  this->setDescription(description);
}

void Property::set(bool value) {
  if(this->isReadOnly()) return;
  {
    PROP_LOCK;
    AUTOCONVERT(MANTLE_PROPERTY_BOOL, value);
  }
  this->fireCallback();
}

void Property::set(std::string value) {
  if(this->isReadOnly()) return;
  {
    PROP_LOCK;
    AUTOCONVERT(MANTLE_PROPERTY_STRING, value);
  }
  this->fireCallback();
}

void Property::set(const char *value) {
  if(this->isReadOnly()) return;
  {
    PROP_LOCK;
    std::string s = std::string(value);
    AUTOCONVERT(MANTLE_PROPERTY_STRING, s);
  }
  this->fireCallback();
}

void Property::set(int value) {
  if(this->isReadOnly()) return;
  {
    PROP_LOCK;
    AUTOCONVERT(MANTLE_PROPERTY_INTEGER, value);
  }
  this->fireCallback();
}

void Property::set(double value) {
  if(this->isReadOnly()) return;
  {
    PROP_LOCK;
    AUTOCONVERT(MANTLE_PROPERTY_DOUBLE, value);
  }
  this->fireCallback();
}

void Property::set(PointList value) {
  if(this->isReadOnly()) return;
  {
    PROP_LOCK;
    AUTOCONVERT(MANTLE_PROPERTY_POINTLIST, value);
  }
  this->fireCallback();
}

Property::~Property() { this->free(); }

PropertyType Property::getType() { return this->type; }

bool Property::asBool() {
  PROP_LOCK;
  return convertToBool(this->type, this->val);
}

std::string Property::asString() {
  PROP_LOCK;
  return convertToString(this->type, this->val);
}

double Property::asDouble() {
  PROP_LOCK;
  return convertToDouble(this->type, this->val);
}

int Property::asInteger() {
  PROP_LOCK;
  return convertToInteger(this->type, this->val);
}

PointList Property::asPointList() {
  PROP_LOCK;
  return convertToPointList(this->type, this->val);
}

void Property::free() {
  if(this->val == nullptr) return;

  switch(this->type) {
    case MANTLE_PROPERTY_STRING:
      delete (std::string *)(this->val);
      break;
    case MANTLE_PROPERTY_BOOL:
      delete static_cast<bool *>(this->val);
      break;
    case MANTLE_PROPERTY_INTEGER:
      delete static_cast<int *>(this->val);
      break;
    case MANTLE_PROPERTY_DOUBLE:
      delete static_cast<double *>(this->val);
      break;
    default:;
  }

  this->val = nullptr;
}

std::string Property::getPropertyTypeName(PropertyType type) {
  switch(type) {
    case MANTLE_PROPERTY_DOUBLE:
      return "double";
    case MANTLE_PROPERTY_INTEGER:
      return "integer";
    case MANTLE_PROPERTY_STRING:
      return "string";
    case MANTLE_PROPERTY_BOOL:
      return "bool";
    case MANTLE_PROPERTY_POINTLIST:
      return "pointlist";
    default:;
  }

  return "unknown";
}

std::ostream &operator<<(std::ostream &o, const Property &p) {
  // Bad bad ... :'(
  Property *f = (Property *)&p;

  switch(f->getType()) {
    case MANTLE_PROPERTY_STRING:
      return o << f->asString();
    case MANTLE_PROPERTY_BOOL:
      return o << f->asBool();
    case MANTLE_PROPERTY_INTEGER:
      return o << f->asInteger();
    case MANTLE_PROPERTY_DOUBLE:
      return o << f->asDouble();
    case MANTLE_PROPERTY_POINTLIST:
      return o << f->asPointList();
    default:;
  }

  return o;
}

std::string Property::getDescription() { return this->description; }

void Property::setDescription(const std::string &description) { this->description = description; }

bool Property::isReadOnly() { return this->readonly; }

void Property::setReadOnly(bool ro) { this->readonly = ro; }

bool Property::haveMin() { return this->have_min; }

bool Property::haveMax() { return this->have_max; }

bool Property::haveChoices() { return this->have_choices; }

int Property::getMin() { return this->val_min; }

int Property::getMax() { return this->val_max; }

std::string Property::getChoices() { return this->val_choices; }

void Property::setMin(int val) {
  this->val_min = val;
  this->have_min = true;
}

void Property::setMax(int val) {
  this->val_max = val;
  this->have_max = true;
}

void Property::setChoices(const std::string &val) {
  this->val_choices = val;
  this->have_choices = true;
}

void Property::addCallback(PropertyCallback callback, void *userdata) {
  std::map<PropertyCallback, void *>::iterator it;
  // ensure no callback already exist for this property
  assert(this->callbacks.find(callback) == this->callbacks.end());
  this->callbacks[callback] = userdata;
}

void Property::fireCallback() {
  std::map<PropertyCallback, void *>::iterator it;
  for(it = this->callbacks.begin(); it != this->callbacks.end(); it++) it->first(this, it->second);
}

void Property::setText(bool is_text) { this->is_text = is_text; }

bool Property::isText() { return this->is_text; }

}  // namespace mantle
