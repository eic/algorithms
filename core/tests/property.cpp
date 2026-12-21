// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (C) 2026 Wouter Deconinck
//
// Tests for Configurable (PropertyMixin) and its self-registering Property<T>
//
#include <algorithms/property.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <istream>
#include <limits>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

using namespace algorithms;

namespace {

enum class Mode { kFast, kSlow };

class Config : public PropertyMixin {
public:
  Property<bool> m_bool{this, "bool", true, "a bool"};
  Property<int> m_int{this, "int", 3, "an int"};
  Property<unsigned> m_uint{this, "uint", 4u, "an unsigned int"};
  Property<float> m_float{this, "float", 1.5f, "a float"};
  Property<double> m_double{this, "double", "a double without default"};
  Property<std::string> m_string{this, "string", "text", "a string"};
  Property<Mode> m_mode{this, "mode", Mode::kFast, "an enum"};
  Property<std::vector<int>> m_ints{this, "ints", {1, 2, 3}, "a vector of ints"};
  Property<std::vector<std::string>> m_strings{this, "strings", {"a", "b"}, "a vector of strings"};
};

} // namespace

TEST_CASE("Properties register themselves with their owner", "[property]") {
  const Config c;
  const auto& props = c.getProperties();

  CHECK(props.size() == 9);
  CHECK(props.at("int").name() == "int");
  CHECK(props.at("int").description() == "an int");
  CHECK(props.at("double").description() == "a double without default");
}

TEST_CASE("Properties without default are missing until set", "[property]") {
  Config c;

  CHECK(c.hasProperty("int"));
  CHECK_FALSE(c.hasProperty("double"));
  CHECK_FALSE(c.hasProperty("unknown"));
  CHECK(c.missingProperties() == std::vector<std::string_view>{"double"});
  CHECK_THROWS_AS(c.validate(), PropertyError);
  CHECK_THROWS_WITH(c.validate(), R"(Missing properties: ["double"])");
  try {
    c.validate();
  } catch (const PropertyError& e) {
    CHECK(std::string{e.type()} == "algorithms::PropertyError");
  }

  c.setProperty("double", 2.5);
  CHECK(c.hasProperty("double"));
  CHECK(c.missingProperties().empty());
  CHECK_NOTHROW(c.validate());
}

TEST_CASE("Properties are set and retrieved through their upcast type", "[property]") {
  Config c;

  c.setProperty("bool", false);
  c.setProperty("int", short{5});
  c.setProperty("uint", uint8_t{6});
  c.setProperty("float", 2.5f);
  c.setProperty("double", 3.5);
  c.setProperty("string", "other");
  c.setProperty("mode", Mode::kSlow);
  c.setProperty("ints", std::vector<int>{4, 5});
  c.setProperty("strings", std::vector<std::string>{"c"});

  CHECK(c.getProperty<bool>("bool") == false);
  CHECK(c.getProperty<int64_t>("int") == 5);
  CHECK(c.getProperty<uint64_t>("uint") == 6);
  CHECK(c.getProperty<double>("float") == 2.5);
  CHECK(c.getProperty<double>("double") == 3.5);
  CHECK(c.getProperty<std::string>("string") == "other");
  CHECK(c.getProperty<int64_t>("mode") == static_cast<int64_t>(Mode::kSlow));
  CHECK(c.getProperty<std::vector<int>>("ints") == std::vector<int>{4, 5});
  CHECK(c.getProperty<std::vector<std::string>>("strings") == std::vector<std::string>{"c"});

  CHECK(c.m_bool == false);
  CHECK(c.m_int == 5);
  CHECK(c.m_uint == 6u);
  CHECK(c.m_float == 2.5f);
  CHECK(c.m_double == 3.5);
  CHECK(c.m_string == "other");
  CHECK(c.m_mode == Mode::kSlow);
}

TEST_CASE("Properties reject unknown names and wrong types", "[property]") {
  Config c;

  CHECK_THROWS_AS(c.setProperty("unknown", 1), std::out_of_range);
  CHECK_THROWS_AS(c.getProperty<int64_t>("unknown"), std::out_of_range);
  CHECK_THROWS_AS(c.setProperty("int", 1.5), PropertyError);
  CHECK_THROWS_AS(c.setProperty("int", "text"), PropertyError);
  CHECK_THROWS_AS(c.setProperty("bool", 1), PropertyError);
  CHECK_THROWS_AS(c.setProperty("int", true), PropertyError);
  CHECK_THROWS_AS(c.setProperty("ints", std::vector<double>{1.5}), PropertyError);
  CHECK_THROWS_AS(c.getProperty<bool>("int"), PropertyError);
  CHECK_THROWS_WITH(c.setProperty("int", 1.5),
                    "Property 'int' of type int cannot be set from a value of type double");
  CHECK_THROWS_WITH(c.setProperty("ints", std::vector<double>{1.5}),
                    "Property 'ints' of type std::vector<int> cannot be set from a value of "
                    "type std::vector<double>");
  CHECK_THROWS_WITH(c.getProperty<bool>("int"), "Property 'int' of type int cannot be "
                                                "retrieved as bool");
  CHECK_THROWS_WITH(c.getProperty<std::vector<std::string>>("ints"),
                    "Property 'ints' of type std::vector<int> cannot be retrieved as "
                    "std::vector<std::string>");
}

TEST_CASE("Properties convert values without loss", "[property]") {
  Config c;

  // integers of other sizes and signedness, within range
  c.setProperty("uint", 7);
  CHECK(c.m_uint == 7u);
  c.setProperty("int", uint64_t{8});
  CHECK(c.m_int == 8);
  CHECK(c.getProperty<int32_t>("int") == 8);
  CHECK(c.getProperty<uint32_t>("int") == 8u);

  // integers to floating point
  c.setProperty("double", 2);
  CHECK(c.m_double == 2.0);
  c.setProperty("float", 3);
  CHECK(c.m_float == 3.0f);

  // element-wise for vectors
  c.setProperty("ints", std::vector<int64_t>{4, 5});
  CHECK(c.m_ints.value() == std::vector<int>{4, 5});
  CHECK(c.getProperty<std::vector<double>>("ints") == std::vector<double>{4., 5.});

  // out of range for the upcast or the declared type
  CHECK_THROWS_AS(c.setProperty("uint", -1), PropertyError);
  CHECK_THROWS_AS(c.setProperty("ints", std::vector<int64_t>{int64_t{1} << 40}), PropertyError);
  CHECK(c.getProperty<int32_t>("uint") == 7);
  c.setProperty("int", -1);
  CHECK_THROWS_AS(c.getProperty<uint32_t>("int"), PropertyError);
}

TEST_CASE("Properties reject integers not exactly representable as floating point", "[property]") {
  Config c;

  // double has a 53-bit mantissa
  constexpr int64_t two53 = int64_t{1} << 53;
  c.setProperty("double", two53);
  CHECK(c.m_double == 9007199254740992.0);
  c.setProperty("double", -two53);
  CHECK(c.m_double == -9007199254740992.0);
  c.setProperty("double", int64_t{1} << 62); // large, but exactly representable
  CHECK(c.m_double == 4611686018427387904.0);
  c.setProperty("double", std::numeric_limits<int64_t>::min());
  CHECK(c.m_double == -9223372036854775808.0);
  CHECK_THROWS_AS(c.setProperty("double", two53 + 1), PropertyError);
  CHECK_THROWS_AS(c.setProperty("double", -two53 - 1), PropertyError);
  CHECK_THROWS_AS(c.setProperty("double", std::numeric_limits<int64_t>::max()), PropertyError);
  CHECK_THROWS_AS(c.setProperty("double", std::numeric_limits<uint64_t>::max()), PropertyError);
  CHECK(c.m_double == -9223372036854775808.0);

  // float has a 24-bit mantissa
  c.setProperty("int", 1 << 24);
  CHECK(c.getProperty<float>("int") == 16777216.0f);
  c.setProperty("int", (1 << 24) + 1);
  CHECK_THROWS_AS(c.getProperty<float>("int"), PropertyError);
  c.setProperty("int", std::numeric_limits<int>::max());
  CHECK_THROWS_AS(c.getProperty<float>("int"), PropertyError);
}

TEST_CASE("Properties convert floating point values without loss", "[property]") {
  Config c;

  // values that are unchanged by the conversion from double to float
  c.setProperty("double", 0.5);
  CHECK(c.getProperty<float>("double") == 0.5f);
  c.setProperty("double", std::numeric_limits<double>::infinity());
  CHECK(c.getProperty<float>("double") == std::numeric_limits<float>::infinity());
  c.setProperty("double", std::numeric_limits<double>::quiet_NaN());
  CHECK(std::isnan(c.getProperty<float>("double")));

  // values that would be rounded or overflow
  c.setProperty("double", 0.1);
  CHECK_THROWS_AS(c.getProperty<float>("double"), PropertyError);
  c.setProperty("double", 1e300);
  CHECK_THROWS_AS(c.getProperty<float>("double"), PropertyError);

  // a Property<float> is set from a double rounded to the nearest float, and its value
  // is retrieved again as that float
  c.setProperty("float", 0.1);
  CHECK(c.m_float == 0.1f);
  CHECK(c.getProperty<float>("float") == 0.1f);
  CHECK(c.getProperty<double>("float") == static_cast<double>(0.1f));
  CHECK_THROWS_WITH(c.setProperty("float", 1e300), "Property 'float': value 1e+300 out of range");
  CHECK(c.m_float == 0.1f);
  c.setProperty("float", -std::numeric_limits<double>::infinity());
  CHECK(c.m_float == -std::numeric_limits<float>::infinity());
}

TEST_CASE("Properties check the range of their declared type", "[property]") {
  class Narrow : public PropertyMixin {
  public:
    Property<uint8_t> m_byte{this, "byte", 1, ""};
    Property<int16_t> m_short{this, "short", 1, ""};
  } n;

  n.setProperty("byte", 255);
  CHECK(n.m_byte == 255);
  CHECK_THROWS_WITH(n.setProperty("byte", 256), "Property 'byte': value 256 out of range");
  CHECK_THROWS_AS(n.setProperty("short", -40000), PropertyError);
  CHECK(n.m_byte == 255);
}

TEST_CASE("Properties without default are value-initialized", "[property]") {
  const Config c;
  CHECK_FALSE(c.m_double.hasValue());
  CHECK(c.m_double.value() == 0.0);
  CHECK(std::get<double>(c.getProperties().at("double").get()) == 0.0);
}

TEST_CASE("Configurables cannot be copied or moved", "[property]") {
  STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<Configurable>);
  STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<Configurable>);
  STATIC_REQUIRE_FALSE(std::is_move_constructible_v<Configurable>);
  STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<Config>);
}

TEST_CASE("Properties require a unique name and a valid owner", "[property]") {
  class Duplicate : public PropertyMixin {
    Property<int> m_a{this, "same", 1, ""};
    Property<int> m_b{this, "same", 2, ""};
  };
  CHECK_THROWS_WITH(Duplicate{}, "Duplicate property name: same");
  CHECK_THROWS_WITH((Configurable::Property<int>{nullptr, "orphan", "no owner"}),
                    "Attempting to create Property 'orphan' without valid owner");
}

TEST_CASE("Properties act as a const value", "[property]") {
  const Config c;

  const int i = c.m_int;
  CHECK(i == 3);
  CHECK(c.m_int.value() == 3);

  CHECK(c.m_int == 3);
  CHECK(3 == c.m_int);
  CHECK(c.m_int != 4);
  CHECK(c.m_int < 4);
  CHECK(c.m_int <= 3);
  CHECK(c.m_int > 2);
  CHECK(c.m_int >= 3);
  CHECK(c.m_int + 1 == 4);
  CHECK(c.m_int - 1 == 2);
  CHECK(c.m_int * 2 == 6);
  CHECK(c.m_int / 3 == 1);
  CHECK(c.m_float * 2.f == 3.f);
}

TEST_CASE("Properties can be printed and formatted", "[property]") {
  const Config c;

  std::ostringstream os;
  os << c.m_int << " " << c.m_string;
  CHECK(os.str() == "3 text");

  CHECK(fmt::format("{} {} {}", c.m_int, c.m_string, c.m_float) == "3 text 1.5");
  CHECK(fmt::format("{:>4}", c.m_int) == "   3");
  CHECK(fmt::format("{}", c.m_ints) == "[1, 2, 3]");
  CHECK(fmt::format("{}", c.m_strings) == R"(["a", "b"])");
}

namespace {
template <class P>
concept Collection = requires(const P& p) {
  p.begin();
  p.end();
  p.size();
  p.empty();
};
template <class P>
concept Streamable = requires(std::ostream& os, const P& p) { os << p; };
template <class T> using Prop = Configurable::Property<T>;
} // namespace

TEST_CASE("Properties only provide collection helpers for collections", "[property]") {
  STATIC_REQUIRE_FALSE(Collection<Prop<int>>);
  STATIC_REQUIRE_FALSE(Collection<Prop<double>>);
  STATIC_REQUIRE(Collection<Prop<std::string>>);
  STATIC_REQUIRE(Collection<Prop<std::vector<int>>>);

  STATIC_REQUIRE_FALSE(fmt::is_range<Prop<std::vector<int>>, char>::value);

  STATIC_REQUIRE(Streamable<Prop<int>>);
  STATIC_REQUIRE_FALSE(Streamable<Prop<Mode>>);
}

TEST_CASE("Properties of containers expose container access", "[property]") {
  Config c;
  const Config& cc = c;

  CHECK(cc.m_ints.size() == 3);
  CHECK_FALSE(cc.m_ints.empty());
  CHECK(cc.m_ints[1] == 2);
  CHECK(c.m_ints[2] == 3);
  CHECK(cc.m_string.length() == 4);
  CHECK(cc.m_string.find("xt") == 2);
  CHECK(cc.m_string[0] == 't');
  CHECK(std::vector<int>(cc.m_ints.begin(), cc.m_ints.end()) == std::vector<int>{1, 2, 3});
  CHECK(std::vector<int>(c.m_ints.begin(), c.m_ints.end()) == std::vector<int>{1, 2, 3});

  int sum = 0;
  for (int v : cc.m_ints) {
    sum += v;
  }
  CHECK(sum == 6);
}

TEST_CASE("Properties can be copied", "[property]") {
  const Config c;
  const auto copy{c.m_strings};
  CHECK(copy.value() == std::vector<std::string>{"a", "b"});
  CHECK(copy.name() == "strings");
  CHECK(copy.hasValue());
}

TEST_CASE("Properties are accessible through PropertyBase", "[property]") {
  Config c;
  auto& base = c.getProperties().at("uint");

  base.set(uint64_t{9});
  CHECK(c.m_uint == 9u);
  CHECK(std::get<uint64_t>(base.get()) == 9);
}

TEST_CASE("Properties can be set from lvalues", "[property]") {
  Config c;
  const int i = 7;
  float f     = 0.5f;
  std::string text{"lvalue"};
  const char* chars = "chars";

  c.setProperty("int", i);
  c.setProperty("float", f);
  c.setProperty("string", text);
  CHECK(c.m_int == 7);
  CHECK(c.m_float == 0.5f);
  CHECK(c.m_string == "lvalue");

  c.setProperty("string", chars);
  CHECK(c.m_string == "chars");
}

namespace {

enum class Sigma { kAbs, kRel };
std::ostream& operator<<(std::ostream& os, Sigma s) {
  return os << (s == Sigma::kAbs ? "abs" : "rel");
}
std::istream& operator>>(std::istream& is, Sigma& s) {
  std::string name;
  is >> name;
  if (name == "abs") {
    s = Sigma::kAbs;
  } else if (name == "rel") {
    s = Sigma::kRel;
  } else {
    is.setstate(std::ios::failbit);
  }
  return is;
}

struct Range {
  double min{0};
  double max{0};
  bool operator==(const Range&) const = default;
};
std::ostream& operator<<(std::ostream& os, const Range& r) { return os << r.min << ":" << r.max; }
std::istream& operator>>(std::istream& is, Range& r) {
  char colon{};
  is >> r.min >> colon >> r.max;
  if (colon != ':') {
    is.setstate(std::ios::failbit);
  }
  return is;
}

// converts to and from std::string itself, without stream operators
class Label {
public:
  Label() = default;
  Label(const std::string& text) : m_text{text} {}
  operator std::string() const { return m_text; }
  bool operator==(const Label&) const = default;

private:
  std::string m_text;
};

// enums with only a name-based operator>> are converted as their underlying integer
enum Level { kLevelLow, kLevelHigh }; // unscoped: insertable as an integer
std::istream& operator>>(std::istream& is, Level& l) {
  std::string name;
  is >> name;
  l = name == "high" ? kLevelHigh : kLevelLow;
  return is;
}
enum class Unit { kCm, kMm };
std::istream& operator>>(std::istream& is, Unit& u) {
  std::string name;
  is >> name;
  u = name == "mm" ? Unit::kMm : Unit::kCm;
  return is;
}
// an unscoped enum with both operators is converted by name
enum Color { kColorRed, kColorGreen };
std::ostream& operator<<(std::ostream& os, Color c) {
  return os << (c == kColorGreen ? "green" : "red");
}
std::istream& operator>>(std::istream& is, Color& c) {
  std::string name;
  is >> name;
  if (name == "green") {
    c = kColorGreen;
  } else if (name == "red") {
    c = kColorRed;
  } else {
    is.setstate(std::ios::failbit);
  }
  return is;
}

class Extended : public PropertyMixin {
public:
  Property<uint8_t> m_byte{this, "byte", 1, ""};
  Property<float> m_float{this, "float", 0.1f, ""};
  Property<double> m_double{this, "double", 0.03, ""};
  Property<Sigma> m_sigma{this, "sigma", Sigma::kAbs, "enum with stream operators"};
  Property<Mode> m_mode{this, "mode", Mode::kSlow, "enum without stream operators"};
  Property<std::vector<float>> m_floats{this, "floats", {0.5f, 1.5f}, ""};
  Property<std::array<double, 2>> m_pair{this, "pair", {1., 2.}, ""};
  Property<std::array<int, 2>> m_ipair{this, "ipair", {3, 4}, ""};
  Property<Range> m_range{this, "range", Range{1., 2.}, "streamable struct"};
  Property<Label> m_label{this, "label", Label{"name"}, "convertible to std::string"};
  Property<Level> m_level{this, "level", kLevelHigh, "unscoped enum, only operator>>"};
  Property<Unit> m_unit{this, "unit", Unit::kMm, "scoped enum, only operator>>"};
  Property<Color> m_color{this, "color", kColorGreen, "unscoped enum, both operators"};
  Property<std::array<std::string, 1>> m_names{this, "names", {""}, ""};
};

} // namespace

TEST_CASE("Properties are represented as strings", "[property]") {
  const Config c;
  CHECK(c.getPropertyString("bool") == "true");
  CHECK(c.getPropertyString("int") == "3");
  CHECK(c.getPropertyString("float") == "1.5");
  CHECK(c.getPropertyString("string") == "text");
  CHECK(c.getPropertyString("ints") == "1,2,3");
  CHECK(c.getPropertyString("strings") == "a,b");

  const Extended e;
  CHECK(e.getPropertyString("byte") == "1");
  CHECK(e.getPropertyString("float") == "0.1");
  CHECK(e.getPropertyString("double") == "0.03");
  CHECK(e.getPropertyString("sigma") == "abs");
  CHECK(e.getPropertyString("mode") == "1");
  CHECK(e.getPropertyString("floats") == "0.5,1.5");
  CHECK(e.getPropertyString("pair") == "1,2");
  CHECK(e.getPropertyString("range") == "1:2");
  CHECK(e.getPropertyString("label") == "name");
  CHECK(e.getPropertyString("level") == "1");
  CHECK(e.getPropertyString("unit") == "1");
  CHECK(e.getPropertyString("color") == "green");
  CHECK(e.getPropertyString("names") == R"("")");
}

TEST_CASE("Enums are converted to strings by name only with both stream operators", "[property]") {
  STATIC_REQUIRE(detail::NamedEnum<Sigma>);
  STATIC_REQUIRE(detail::NamedEnum<Color>);
  STATIC_REQUIRE_FALSE(detail::NamedEnum<Mode>);
  STATIC_REQUIRE_FALSE(detail::NamedEnum<Level>); // operator<< only through int
  STATIC_REQUIRE_FALSE(detail::NamedEnum<Unit>);

  Extended e;
  e.setPropertyString("level", "0");
  CHECK(e.m_level == kLevelLow);
  e.setPropertyString("unit", "0");
  CHECK(e.m_unit == Unit::kCm);
  CHECK_THROWS_AS(e.setPropertyString("unit", "mm"), PropertyError);
  e.setPropertyString("color", "red");
  CHECK(e.m_color == kColorRed);
  CHECK_THROWS_AS(e.setPropertyString("color", "0"), PropertyError);
  // each property parses its own representation
  for (const auto& [name, prop] : e.getProperties()) {
    INFO(name);
    const auto text = prop.str();
    prop.parse(text);
    CHECK(prop.str() == text);
  }

  // the name-based operator>> exist, but are not used for Properties
  Level level{kLevelLow};
  Unit unit{Unit::kCm};
  std::istringstream{"high"} >> level;
  std::istringstream{"mm"} >> unit;
  CHECK(level == kLevelHigh);
  CHECK(unit == Unit::kMm);
}

TEST_CASE("Types convertible to and from std::string are Properties", "[property]") {
  Extended e;
  CHECK(e.m_label.value() == Label{"name"});
  CHECK(std::get<std::string>(e.getProperties().at("label").get()) == "name");
  e.setPropertyString("label", "other");
  CHECK(e.m_label.value() == Label{"other"});
  e.setProperty("label", std::string{"third"});
  CHECK(e.getPropertyString("label") == "third");
}

TEST_CASE("Sequences of strings are quoted where needed", "[property]") {
  Config c;
  const std::vector<std::vector<std::string>> cases{{},
                                                    {""},
                                                    {"", ""},
                                                    {"a,b"},
                                                    {" padded "},
                                                    {"\""},
                                                    {"\"q\" x"},
                                                    {"back\\slash", "a\"b"},
                                                    {"a", "", "b"},
                                                    {"plain", "words"}};
  for (const auto& strings : cases) {
    c.setProperty("strings", strings);
    const auto text = c.getPropertyString("strings");
    c.setProperty("strings", std::vector<std::string>{"reset"});
    c.setPropertyString("strings", text);
    CHECK(c.m_strings.value() == strings);
  }

  c.setProperty("strings", std::vector<std::string>{"", "a,b", "c"});
  CHECK(c.getPropertyString("strings") == R"("","a,b",c)");
  c.setPropertyString("strings", R"( "x\"y" , z ,"")");
  CHECK(c.m_strings.value() == std::vector<std::string>{"x\"y", "z", ""});
  c.setPropertyString("strings", "");
  CHECK(c.m_strings.empty());
  CHECK_THROWS_AS(c.setPropertyString("strings", R"("unterminated)"), PropertyError);
  CHECK_THROWS_AS(c.setPropertyString("strings", R"("a"b)"), PropertyError);
  CHECK_THROWS_AS(c.setPropertyString("strings", R"("a\)"), PropertyError);

  Extended e;
  e.setPropertyString("names", R"("")");
  CHECK(e.m_names.value() == std::array<std::string, 1>{""});
  e.setPropertyString("names", "x");
  CHECK(e.m_names.value() == std::array<std::string, 1>{"x"});
  e.setPropertyString("names", R"(" ")");
  CHECK(e.m_names.value() == std::array<std::string, 1>{" "});
  CHECK(e.getPropertyString("names") == R"(" ")");
  CHECK_THROWS_AS(e.setPropertyString("names", ""), PropertyError);
}

TEST_CASE("Properties are parsed from strings", "[property]") {
  Config c;
  c.setPropertyString("bool", "false");
  c.setPropertyString("int", " -4 ");
  c.setPropertyString("double", "1e-3");
  c.setPropertyString("string", " spaced ");
  c.setPropertyString("ints", "4, 5");
  c.setPropertyString("strings", "x, y");
  CHECK(c.m_bool == false);
  CHECK(c.m_int == -4);
  CHECK(c.m_double == 1e-3);
  CHECK(c.m_string == " spaced ");
  CHECK(c.m_ints.value() == std::vector<int>{4, 5});
  CHECK(c.m_strings.value() == std::vector<std::string>{"x", "y"});
  c.setPropertyString("ints", "");
  CHECK(c.m_ints.empty());

  Extended e;
  e.setPropertyString("byte", "2");
  CHECK(e.m_byte == 2); // a number, not the character '2'
  e.setPropertyString("sigma", "rel");
  CHECK(e.m_sigma == Sigma::kRel);
  e.setPropertyString("mode", "0");
  CHECK(e.m_mode == Mode::kFast);
  e.setPropertyString("pair", "5,6");
  CHECK(e.m_pair.value() == std::array<double, 2>{5., 6.});
  e.setPropertyString("range", "3:4");
  CHECK(e.m_range.value() == Range{3., 4.});

  CHECK_THROWS_WITH(c.setPropertyString("int", "1.5"), "Property 'int': cannot parse '1.5'");
  CHECK_THROWS_AS(c.setPropertyString("int", "abc"), PropertyError);
  CHECK_THROWS_AS(c.setPropertyString("bool", "yes"), PropertyError);
  CHECK_THROWS_AS(e.setPropertyString("byte", "256"), PropertyError);
  CHECK_THROWS_AS(e.setPropertyString("sigma", "relative"), PropertyError);
  CHECK_THROWS_AS(e.setPropertyString("pair", "1"), PropertyError);
  CHECK_THROWS_AS(e.setPropertyString("range", "3-4"), PropertyError);
  // a sign after '+'
  CHECK_THROWS_AS(c.setPropertyString("int", "+-4"), PropertyError);
  CHECK_THROWS_AS(c.setPropertyString("int", "++4"), PropertyError);
  CHECK_THROWS_AS(c.setPropertyString("uint", "+-4"), PropertyError);
  CHECK_THROWS_AS(c.setPropertyString("double", "+-0.5"), PropertyError);
  CHECK_THROWS_AS(c.setPropertyString("double", "+"), PropertyError);
  // failed parsing leaves the value unchanged
  CHECK(c.m_int == -4);
  CHECK(e.m_pair.value() == std::array<double, 2>{5., 6.});
  c.setPropertyString("int", "+4");
  CHECK(c.m_int == 4);
  c.setPropertyString("double", " +0.5");
  CHECK(c.m_double == 0.5);
}

TEST_CASE("Properties of further types map onto PropertyValue alternatives", "[property]") {
  STATIC_REQUIRE(std::is_same_v<Prop<std::vector<float>>::impl_type, std::vector<double>>);
  STATIC_REQUIRE(std::is_same_v<Prop<std::array<double, 2>>::impl_type, std::vector<double>>);
  STATIC_REQUIRE(std::is_same_v<Prop<std::array<int, 2>>::impl_type, std::vector<int64_t>>);
  STATIC_REQUIRE(std::is_same_v<Prop<Range>::impl_type, std::string>);
  // unchanged representations
  STATIC_REQUIRE(std::is_same_v<Prop<std::vector<int>>::impl_type, std::vector<int32_t>>);
  STATIC_REQUIRE(std::is_same_v<Prop<Sigma>::impl_type, int64_t>);

  Extended e;
  CHECK(std::get<std::vector<double>>(e.getProperties().at("pair").get()) ==
        std::vector<double>{1., 2.});
  CHECK(std::get<std::string>(e.getProperties().at("range").get()) == "1:2");

  e.setProperty("pair", std::vector<double>{7., 8.});
  CHECK(e.m_pair.value() == std::array<double, 2>{7., 8.});
  e.setProperty("pair", std::array<double, 2>{9., 10.});
  CHECK(e.m_pair.value() == std::array<double, 2>{9., 10.});
  CHECK_THROWS_WITH(e.setProperty("pair", std::vector<double>{1., 2., 3.}),
                    "Property 'pair': 3 elements given, 2 required");
  e.setProperty("floats", std::vector<double>{2.5});
  CHECK(e.m_floats.value() == std::vector<float>{2.5f});
  CHECK_THROWS_WITH(e.setProperty("floats", std::vector<double>{1e300}),
                    "Property 'floats': element 1e+300 out of range");
  CHECK(e.m_floats.value() == std::vector<float>{2.5f});
  e.setProperty("range", Range{5., 6.});
  CHECK(e.m_range.value() == Range{5., 6.});
  e.setProperty("range", std::string{"7:8"});
  CHECK(e.m_range.value() == Range{7., 8.});
  CHECK_THROWS_AS(e.setProperty("range", std::string{"bad"}), PropertyError);
}

namespace {

struct BoundConfig {
  double cut{1.5};
  std::vector<int> layers{1, 2};
  Sigma sigma{Sigma::kRel};
};

class Bound : public PropertyMixin {
public:
  BoundConfig m_cfg;
  PropertyRef<double> m_cut{this, "cut", m_cfg.cut, "bound to a config field"};
  PropertyRef<std::vector<int>> m_layers{this, "layers", m_cfg.layers, ""};
  PropertyRef<Sigma> m_sigma{this, "sigma", m_cfg.sigma, ""};
  Property<int> m_own{this, "own", 1, "an own value"};
};

} // namespace

TEST_CASE("PropertyRef refers to an existing variable", "[property]") {
  Bound b;
  CHECK(b.hasProperty("cut"));
  CHECK(b.m_cut == 1.5);
  CHECK(b.getPropertyString("sigma") == "rel");

  // setting the property sets the variable
  b.setProperty("cut", 2.5);
  CHECK(b.m_cfg.cut == 2.5);
  b.setPropertyString("layers", "3,4,5");
  CHECK(b.m_cfg.layers == std::vector<int>{3, 4, 5});

  // changing the variable, e.g. by assigning a whole config struct, changes the property
  b.m_cfg = BoundConfig{.cut = 0.5, .layers = {6}, .sigma = Sigma::kAbs};
  CHECK(b.m_cut == 0.5);
  CHECK(b.m_layers.size() == 1);
  CHECK(std::get<std::vector<int32_t>>(b.getProperties().at("layers").get()) ==
        std::vector<int32_t>{6});
  CHECK(fmt::format("{} {}", b.m_cut, b.m_layers) == "0.5 [6]");
}

TEST_CASE("Copies of Properties hold their own value or refer to the same variable", "[property]") {
  Bound b;
  const auto own{b.m_own};
  const auto ref{b.m_cut};
  b.setProperty("own", 2);
  b.setProperty("cut", 3.5);
  CHECK(own == 1);
  CHECK(ref == 3.5);
}

TEST_CASE("Defaults do not override explicitly set values", "[property]") {
  Config c;
  CHECK(c.getProperties().at("int").isDefault());

  c.setDefaults({{"int", 10}, {"string", std::string{"default"}}});
  CHECK(c.m_int == 10);
  CHECK(c.m_string == "default");
  CHECK(c.getProperties().at("int").isDefault());

  c.setProperty("int", 11);
  CHECK_FALSE(c.getProperties().at("int").isDefault());
  c.setDefaults({{"int", 12}});
  CHECK(c.m_int == 11);

  // an invalid default is rejected, also if it would not be used, so the outcome does not
  // depend on whether defaults or explicit values are applied first
  CHECK_THROWS_AS(c.setDefaults({{"int", 1.5}}), PropertyError);
  CHECK_THROWS_AS(c.getProperties().at("int").parseDefault("text"), PropertyError);
  CHECK(c.m_int == 11);
  CHECK_FALSE(c.getProperties().at("int").isDefault());
  Config d;
  CHECK_THROWS_AS(d.setDefaults({{"int", 1.5}}), PropertyError);
  d.setProperty("int", 11);
  CHECK(d.m_int == 11);

  // a default for a property without a value gives it a value
  c.getProperties().at("double").parseDefault("0.25");
  CHECK(c.hasProperty("double"));
  CHECK(c.m_double == 0.25);
  CHECK(c.getProperties().at("double").isDefault());
}

TEST_CASE("Several properties are set at once", "[property]") {
  Config c;
  c.setProperties({{"int", 5}, {"double", 2.5}, {"ints", std::vector<int64_t>{7}}});
  CHECK(c.m_int == 5);
  CHECK(c.m_double == 2.5);
  CHECK(c.m_ints.value() == std::vector<int>{7});
  CHECK_FALSE(c.getProperties().at("int").isDefault());

  // unknown names are rejected before anything is set
  CHECK_THROWS_WITH(c.setProperties({{"int", 6}, {"typo", 1}, {"other", 2}}),
                    R"(Unknown properties: ["other", "typo"])");
  CHECK(c.m_int == 5);
}
