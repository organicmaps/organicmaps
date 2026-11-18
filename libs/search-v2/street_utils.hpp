#pragma once

#include "search-v2/settings.hpp"

#include <string>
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

}  // namespace street
}  // namespace search::v2
