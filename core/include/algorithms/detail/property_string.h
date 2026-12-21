// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (C) 2026 Wouter Deconinck
//
// Conversion of Property values to and from strings, for frameworks that configure
// algorithms with text (command line, option files), and for value types that are not
// one of the PropertyValue alternatives.
//
// Format:
//  - std::string, and types convertible to and constructible from std::string: as is
//  - bool: "true"/"false" (parsed also from "1"/"0")
//  - integers (including int8_t/uint8_t): decimal numbers, range-checked
//  - floating point: shortest representation that round-trips (e.g. 0.1f -> "0.1")
//  - enums: operator<< / operator>> if both are declared for the enum (so names can be
//    used), otherwise the underlying integer
//  - std::vector and std::array: comma-separated elements ("1,2,3"), whitespace around
//    elements is ignored; std::array requires exactly N elements. Elements that are empty,
//    contain a comma, start with a double quote, or have leading or trailing whitespace
//    are double-quoted, with backslash escapes for '"' and '\\'. For example, the elements
//    {"", "a,b", "c"} are written as: "","a,b",c (and no elements as an empty string).
//  - other types: operator<< / operator>>; parsing must consume the whole string
//
#pragma once

#include <array>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <istream>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

#include <fmt/format.h>

namespace algorithms::detail {

template <class T> struct is_std_array : std::false_type {};
template <class T, std::size_t N> struct is_std_array<std::array<T, N>> : std::true_type {};
template <class T> struct is_std_vector_like : std::false_type {};
template <class T, class A> struct is_std_vector_like<std::vector<T, A>> : std::true_type {};
template <class T>
concept PropertySequence = is_std_array<T>::value || is_std_vector_like<T>::value;

template <class T>
concept OStreamable = requires(std::ostream& os, const T& v) { os << v; };
template <class T>
concept IStreamable = requires(std::istream& is, T& v) { is >> v; };

// Types that convert to and from std::string themselves, e.g. with operator std::string()
// and a constructor from std::string
template <class T>
concept StringLike = !std::is_same_v<T, std::string> && std::is_convertible_v<T, std::string> &&
                     std::is_constructible_v<T, std::string>;

// Whether operator<< is declared for the enum E itself. An unscoped enum is also insertable
// through its implicit conversion to an integer, so the probe declares a fallback that is
// a better match than that conversion, but worse than a (non-template) operator<< for E.
namespace enum_insertion_probe {
  struct fallback {};
  template <class E>
    requires std::is_enum_v<E>
  fallback operator<<(std::ostream&, const E&);
  template <class E>
  concept Declared = !requires(std::ostream& os, const E& v) {
    { os << v } -> std::same_as<fallback>;
  };
} // namespace enum_insertion_probe

// Enums that are converted to and from strings by name, with their own operator<< and
// operator>> (otherwise they are converted as their underlying integer)
template <class T>
concept NamedEnum = std::is_enum_v<T> && enum_insertion_probe::Declared<T> && IStreamable<T>;

// Types whose values can be converted to and from strings
template <class T> constexpr bool is_string_convertible() {
  if constexpr (std::is_same_v<T, std::string> || StringLike<T> || std::is_arithmetic_v<T> ||
                std::is_enum_v<T>) {
    return true;
  } else if constexpr (PropertySequence<T>) {
    return is_string_convertible<typename T::value_type>();
  } else {
    return OStreamable<T> && IStreamable<T> && std::default_initializable<T>;
  }
}
template <class T>
concept StringConvertible = is_string_convertible<T>();

inline std::string_view trim(std::string_view s) {
  constexpr std::string_view whitespace = " \t\n\r\f\v";
  const auto first                      = s.find_first_not_of(whitespace);
  if (first == std::string_view::npos) {
    return {};
  }
  const auto last = s.find_last_not_of(whitespace);
  return s.substr(first, last - first + 1);
}

// Skip a leading '+' of a number, which std::from_chars does not accept; returns nullptr
// if it is followed by another sign (e.g. "+-4")
inline const char* skip_plus(std::string_view s) {
  if (!s.starts_with('+')) {
    return s.data();
  }
  if (s.size() > 1 && (s[1] == '+' || s[1] == '-')) {
    return nullptr;
  }
  return s.data() + 1;
}

// Quoting of sequence elements (see the format above)
inline bool needs_quotes(std::string_view element) {
  return element.empty() || element.find(',') != std::string_view::npos || element.front() == '"' ||
         trim(element).size() != element.size();
}
inline std::string quote_element(std::string_view element) {
  std::string out{'"'};
  for (const char ch : element) {
    if (ch == '"' || ch == '\\') {
      out += '\\';
    }
    out += ch;
  }
  out += '"';
  return out;
}

// Split comma-separated, optionally quoted elements; returns false if quotes are malformed
inline bool split_elements(std::string_view text, std::vector<std::string>& elements) {
  if (trim(text).empty()) {
    return true;
  }
  std::size_t pos = 0;
  while (true) {
    const auto first = text.find_first_not_of(" \t\n\r\f\v", pos);
    if (first != std::string_view::npos && text[first] == '"') {
      std::string element;
      pos = first + 1;
      for (; pos < text.size() && text[pos] != '"'; ++pos) {
        if (text[pos] == '\\' && ++pos == text.size()) {
          return false;
        }
        element += text[pos];
      }
      if (pos == text.size()) {
        return false; // no closing quote
      }
      ++pos;
      const auto after = text.find_first_not_of(" \t\n\r\f\v", pos);
      if (after != std::string_view::npos && text[after] != ',') {
        return false; // text after the closing quote
      }
      elements.push_back(std::move(element));
      pos = after;
    } else {
      const auto comma = text.find(',', pos);
      elements.emplace_back(trim(text.substr(pos, comma - pos)));
      pos = comma;
    }
    if (pos == std::string_view::npos) {
      return true;
    }
    ++pos; // past the comma
  }
}

template <StringConvertible T> std::string to_string(const T& value) {
  if constexpr (std::is_same_v<T, std::string>) {
    return value;
  } else if constexpr (StringLike<T>) {
    return static_cast<std::string>(value);
  } else if constexpr (std::is_same_v<T, bool>) {
    return value ? "true" : "false";
  } else if constexpr (std::is_same_v<T, char> || std::is_same_v<T, signed char> ||
                       std::is_same_v<T, unsigned char>) {
    // as numbers, not characters
    return fmt::format("{}", static_cast<int>(value));
  } else if constexpr (std::is_arithmetic_v<T>) {
    return fmt::format("{}", value);
  } else if constexpr (PropertySequence<T>) {
    std::string out;
    for (bool first = true; const auto& element : value) {
      if (!first) {
        out += ",";
      }
      first                     = false;
      const auto element_string = to_string(static_cast<typename T::value_type>(element));
      out += detail::needs_quotes(element_string) ? detail::quote_element(element_string)
                                                  : element_string;
    }
    return out;
  } else if constexpr (std::is_enum_v<T> && !NamedEnum<T>) {
    return fmt::format("{}", static_cast<std::underlying_type_t<T>>(value));
  } else {
    std::ostringstream os;
    os << value;
    return os.str();
  }
}

// Parse a string into value; returns false (leaving value unspecified) on failure
template <StringConvertible T> bool from_string(std::string_view text, T& value) {
  if constexpr (std::is_same_v<T, std::string>) {
    value = std::string{text};
    return true;
  } else if constexpr (StringLike<T>) {
    value = T(std::string{text});
    return true;
  } else if constexpr (std::is_same_v<T, bool>) {
    const auto s = trim(text);
    if (s == "true" || s == "1") {
      value = true;
    } else if (s == "false" || s == "0") {
      value = false;
    } else {
      return false;
    }
    return true;
  } else if constexpr (std::is_integral_v<T>) {
    const auto s = trim(text);
    // parse as a wide integer, so (u)int8_t is a number and the range check is explicit
    using wide_type = std::conditional_t<std::is_signed_v<T>, long long, unsigned long long>;
    wide_type wide{};
    const auto* begin = skip_plus(s);
    if (begin == nullptr) {
      return false;
    }
    const auto [ptr, ec] = std::from_chars(begin, s.data() + s.size(), wide);
    if (ec != std::errc{} || ptr != s.data() + s.size() || s.empty() || !std::in_range<T>(wide)) {
      return false;
    }
    value = static_cast<T>(wide);
    return true;
  } else if constexpr (std::is_floating_point_v<T>) {
    const auto s      = trim(text);
    const auto* begin = skip_plus(s);
    if (begin == nullptr) {
      return false;
    }
    const auto [ptr, ec] = std::from_chars(begin, s.data() + s.size(), value);
    return ec == std::errc{} && ptr == s.data() + s.size() && !s.empty();
  } else if constexpr (PropertySequence<T>) {
    std::vector<std::string> tokens;
    if (!split_elements(text, tokens)) {
      return false;
    }
    std::vector<typename T::value_type> elements;
    elements.reserve(tokens.size());
    for (const auto& token : tokens) {
      typename T::value_type element{};
      if (!from_string(token, element)) {
        return false;
      }
      elements.push_back(std::move(element));
    }
    if constexpr (is_std_array<T>::value) {
      if (elements.size() != value.size()) {
        return false;
      }
      std::move(elements.begin(), elements.end(), value.begin());
    } else {
      value = T(elements.begin(), elements.end());
    }
    return true;
  } else if constexpr (std::is_enum_v<T> && !NamedEnum<T>) {
    std::underlying_type_t<T> underlying{};
    if (!from_string(text, underlying)) {
      return false;
    }
    value = static_cast<T>(underlying);
    return true;
  } else {
    std::istringstream is{std::string{trim(text)}};
    is >> value;
    return !is.fail() && (is >> std::ws).eof();
  }
}

} // namespace algorithms::detail
