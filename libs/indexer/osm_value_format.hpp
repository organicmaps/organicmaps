#pragma once

#include <string>
#include <string_view>

namespace osm
{
/// @name Pure OSM tag value formatters: a raw OSM value in, the value the map stores out.
/// The generator applies them on import (generator/osm2meta.cpp), and anything that has to compare a
/// raw OSM value against what the map shows - the editor, telling a third-party edit from an
/// import-time reformatting - has to reproduce them. An empty result means the value is dropped on
/// import.
/// @note These bound what the generator stores, not what a user may type: EditableMapObject's
/// validators for the same tags are deliberately stricter (see EditableMapObject::IsValidMetadata,
/// e.g. building levels are 1..50 integers there and 0..167 with fractions here).
//@{
std::string ValidateAndFormat_stars(std::string const & value);
/// @note Not ValidateAndFormat_website() from indexer/validate_and_format_contacts.hpp, which
/// formats the same tag in the opposite direction: that one prepends a scheme to what a user typed,
/// this one strips a trailing slash on import.
std::string ValidateAndFormat_url(std::string value);
std::string ValidateAndFormat_internet(std::string value);
std::string ValidateAndFormat_height(std::string const & value);
std::string ValidateAndFormat_building_levels(std::string value);
std::string ValidateAndFormat_level(std::string value);
std::string ValidateAndFormat_drive_through(std::string value);
std::string ValidateAndFormat_self_service(std::string value);
std::string ValidateAndFormat_outdoor_seating(std::string value);
//@}

/// One cuisine token, normalized exactly as the generator does before it looks the classifier type up
/// (generator/osm2type.cpp): lower-cased, with repeated spaces collapsed and every space turned into
/// an underscore, and the duplicate spellings folded ("bbq" and "barbeque" into "barbecue",
/// "doughnut" into "donut", "steak" into "steak_house", "coffee" into "coffee_shop"). The caller
/// splits the tag value on ',' and ';' and drops the tokens that normalize to nothing.
std::string NormalizeCuisineToken(std::string_view value);
}  // namespace osm
