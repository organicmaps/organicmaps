#pragma once

#include "search-v2/settings.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace search::v2
{
namespace street
{

/// Used in DACH countries.
/// @return "Hauptstraße" -> { "Haupt", "Hauptstr" }
std::vector<std::string> GetEqualIndexCandidates(SettingsHandle const & settings, std::string const & canonical);
/// The same for a query token, which may also end with the abbreviation of the type: "xyzstr".
/// Short abbreviations do not split, "hamburg" is not "hambur gasse".
std::vector<std::string> GetEqualQueryCandidates(SettingsHandle const & settings, std::string const & canonical);

/// The systems of the routes of the US which a name tells by its words: "State Route 19", "County Road 6", "US Highway
/// 20". Any: a route without the word of its system, "Route 9" is "US 9", "NY 9" or "CR 9".
enum class RouteSystem : uint8_t
{
  State,
  County,
  US,
  Any
};

/// @return The key of a route in the index of the street names, "#sr19" of "State Route 19". The roads of a route have
/// it by their names ("State Highway 19") and refs ("NY 19", "SR 19"), and the key of their number alone, "#rt19",
/// @see generator::GetRouteKeys. A query takes them by it, @see Tokenizer::GetRoute. No word of a name or of a query
/// starts with '#', a delimiter: neither a prefix nor a typo finds a key.
std::string GetRouteKey(RouteSystem system, std::string_view number);

}  // namespace street
}  // namespace search::v2
