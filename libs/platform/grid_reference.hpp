#pragma once

#include "geometry/geodesy.hpp"

#include "base/math.hpp"
#include "base/string_utils.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace grid_reference
{
inline std::string Normalize(std::string_view gridRef)
{
  std::string s;
  s.reserve(gridRef.size());
  for (char c : gridRef)
  {
    if (c == ' ' || c == '\t')
      continue;
    s += strings::AsciiToUpper(c);
  }
  return s;
}

// Both grids measure offsets from the southwest corner of a 100 km square.
inline std::string Format(std::string square, geodesy::EN const & en, int figures)
{
  figures = math::Clamp(figures, 1, 5);
  long const divisor = math::PowUint(10L, static_cast<uint64_t>(5 - figures));
  for (double const coordinate : {en.easting, en.northing})
  {
    square += ' ';
    square += strings::to_string_width(static_cast<long>(coordinate) % 100000 / divisor, figures);
  }
  return square;
}

inline std::optional<geodesy::EN> ParseCoordinates(std::string_view digits, int e100k, int n100k)
{
  if (digits.empty() || digits.size() % 2 != 0 || digits.size() > 10)
    return {};

  size_t const figures = digits.size() / 2;
  long e = 0, n = 0;
  for (size_t i = 0; i < figures; ++i)
  {
    if (digits[i] < '0' || digits[i] > '9' || digits[figures + i] < '0' || digits[figures + i] > '9')
      return {};
    e = e * 10 + (digits[i] - '0');
    n = n * 10 + (digits[figures + i] - '0');
  }

  // Scale the partial reference up to metres within the 100 km square (refers to its SW corner).
  long const multiplier = math::PowUint(10L, static_cast<uint64_t>(5 - figures));
  return geodesy::EN{static_cast<double>(e100k * 100000 + e * multiplier),
                     static_cast<double>(n100k * 100000 + n * multiplier)};
}
}  // namespace grid_reference
