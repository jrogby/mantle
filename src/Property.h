
#pragma once

#include <ostream>
#include <string>
#include <vector>
#include <map>

namespace mantle {

typedef struct _moPoint {
  double x;
  double y;
} Point;

typedef std::vector<Point> PointList;

typedef enum _moPropertyType {
  MANTLE_PROPERTY_NONE,
  MANTLE_PROPERTY_BOOL,
  MANTLE_PROPERTY_STRING,
  MANTLE_PROPERTY_INTEGER,
  MANTLE_PROPERTY_DOUBLE,
  MANTLE_PROPERTY_POINTLIST,
} PropertyType;

class Property;

typedef void (*PropertyCallback)(Property *property, void *userdata);

class Property {
 public:
  Property(bool value, const std::string &description = "");
  Property(const char *value, const std::string &description = "");
  Property(std::string value, const std::string &description = "");
  Property(int value, const std::string &description = "");
  Property(double value, const std::string &description = "");
  Property(PointList, const std::string &description = "");
  ~Property();

  PropertyType getType();

  void setDescription(const std::string &desc);
  std::string getDescription();

  void setReadOnly(bool);
  bool isReadOnly();
  // set a read-only value from the module itself (e.g. info about a loaded model)
  void setInfo(const std::string &value);

  bool asBool();
  std::string asString();
  double asDouble();
  int asInteger();
  PointList asPointList();

  void set(bool value);
  void set(std::string value);
  void set(const char *value);
  void set(int value);
  void set(double value);
  void set(PointList value);

  bool haveMin();
  bool haveMax();
  bool haveChoices();
  double getMin();
  double getMax();
  std::string getChoices();
  void setMin(double val);
  void setMax(double val);
  void setChoices(const std::string &val);

  void setText(bool is_text);
  bool isText();

  // GUI section the property is shown in ("" = the module's main section),
  // and its position: properties keep the order they were created in
  void setGroup(const std::string &group);
  const std::string &getGroup() const { return this->group; }
  int getOrder() const { return this->order; }
  void setOrder(int o) { this->order = o; }
  static int nextOrder();  // after every property created so far

  // GUI shows the property only when another one matches: "key=value",
  // "key!=value" or "key~text" (contains); "" = always
  // name shown in the GUI instead of the key ("" = derived from the key)
  void setLabel(const std::string &l) { this->label = l; }
  const std::string &getLabel() const { return this->label; }

  void setShowIf(const std::string &cond) { this->show_if = cond; }
  const std::string &getShowIf() const { return this->show_if; }

  void addCallback(PropertyCallback callback, void *userdata);

  friend std::ostream &operator<<(std::ostream &o, const Property &f);

  static std::string getPropertyTypeName(PropertyType type);

 private:
  Property(const Property &property);
  PropertyType type;
  std::map<PropertyCallback, void *> callbacks;
  std::string description;
  void *val;
  bool readonly{};
  bool have_min{};
  bool have_max{};
  bool have_choices{};
  bool is_text{};
  double val_min{};
  double val_max{};
  std::string val_choices;
  std::string group;
  std::string show_if;
  std::string label;
  int order{};

  void free();
  void init(const std::string &description);
  void fireCallback();
};

}  // namespace mantle
