#include "indexer/osm_value_format.hpp"

#include "platform/measurement_utils.hpp"

#include "base/math.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <cstdlib>
#include <string_view>

namespace osm
{
namespace
{
// https://en.wikipedia.org/wiki/List_of_tallest_buildings_in_the_world
auto constexpr kMaxBuildingLevelsInTheWorld = 167;

bool Prefix2Double(std::string const & str, double & d)
{
  char * stop;
  char const * s = str.c_str();
  // TODO: Replace with a faster and locale-ignored double conversion.
  d = std::strtod(s, &stop);
  return (s != stop && math::is_finite(d));
}
}  // namespace

std::string ValidateAndFormat_stars(std::string const & value)
{
  if (value.empty())
    return {};

  // We are accepting stars from 1 to 7.
  if (value[0] <= '0' || value[0] > '7')
    return {};

  // Ignore numbers larger than 9.
  if (value.size() > 1 && strings::IsASCIIDigit(value[1]))
    return {};

  return std::string(1, value[0]);
}

std::string ValidateAndFormat_url(std::string value)
{
  // Remove the last slash if it's after the hostname to beautify URLs in the UI and save a byte of space:
  // https://www.test.com/ => https://www.test.com
  // www.test.com/ => www.test.com
  // www.test.com/path => www.test.com/path
  // www.test.com/path/ => www.test.com/path/
  constexpr std::string_view kHttps = "https://";
  constexpr std::string_view kHttp = "http://";
  size_t start = 0;
  if (value.starts_with(kHttps))
    start = kHttps.size();
  else if (value.starts_with(kHttp))
    start = kHttp.size();
  auto const first = value.find('/', start);
  if (first != std::string::npos && first + 1 == value.size())
    value.pop_back();
  return value;
}

std::string ValidateAndFormat_internet(std::string value)
{
  strings::AsciiToLower(value);
  if (value == "wlan" || value == "wired" || value == "terminal" || value == "yes" || value == "no")
    return value;
  // Process additional top tags.
  if (value == "free" || value == "wifi" || value == "public")
    return "wlan";
  return {};
}

std::string ValidateAndFormat_height(std::string const & value)
{
  return measurement_utils::OSMDistanceToMetersString(value, false /*supportZeroAndNegativeValues*/, 1);
}

std::string ValidateAndFormat_building_levels(std::string value)
{
  // Some mappers use full width unicode digits. We can handle that.
  strings::NormalizeDigits(value);
  // value of building_levels is only one number
  double levels;
  if (Prefix2Double(value, levels) && levels >= 0 && levels <= kMaxBuildingLevelsInTheWorld)
    return strings::to_string_dac(levels, 1);

  return {};
}

std::string ValidateAndFormat_level(std::string value)
{
  // Some mappers use full width unicode digits. We can handle that.
  strings::NormalizeDigits(value);
  // value of level can be more than one number, so e.g. "1;2" or "3-5"
  return value;
}

std::string ValidateAndFormat_drive_through(std::string value)
{
  strings::AsciiToLower(value);
  if (value == "yes" || value == "no")
    return value;
  return {};
}

std::string ValidateAndFormat_self_service(std::string value)
{
  strings::AsciiToLower(value);
  if (value == "yes" || value == "only" || value == "partially" || value == "no")
    return value;
  return {};
}

std::string ValidateAndFormat_outdoor_seating(std::string value)
{
  strings::AsciiToLower(value);
  if (value == "yes" || value == "no")
    return value;
  return {};
}

std::string NormalizeCuisineToken(std::string_view value)
{
  std::string token{value};
  strings::MakeLowerCaseInplace(token);
  strings::Trim(token, " ");
  auto const isRepeatedSpace = [](char lhs, char rhs) { return lhs == rhs && lhs == ' '; };
  token.erase(std::unique(token.begin(), token.end(), isRepeatedSpace), token.end());
  std::replace(token.begin(), token.end(), ' ', '_');

  // Avoid duplication for some cuisines.
  if (token == "bbq" || token == "barbeque")
    return "barbecue";
  if (token == "doughnut")
    return "donut";
  if (token == "steak")
    return "steak_house";
  if (token == "coffee")
    return "coffee_shop";

  return token;
}
}  // namespace osm
