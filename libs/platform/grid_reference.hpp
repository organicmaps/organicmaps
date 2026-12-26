#pragma once

#include "geometry/geodesy.hpp"

#include "base/math.hpp"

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
    if (c >= 'a' && c <= 'z')
      c -= 'a' - 'A';
    s += c;
  }
  return s;
}

// British and Irish references use the same numeric offsets in a 100 km grid square.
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
