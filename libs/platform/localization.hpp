#pragma once

#include <memory>
#include <string>

#include "platform/measurement_utils.hpp"

namespace platform
{
class StringCollator
{
public:
  virtual ~StringCollator() = default;
  virtual bool Less(std::string const & lhs, std::string const & rhs) const = 0;
};

/// Compares numbers by value: "Day 2" < "Day 10".
/// Needs the ICU data directory set by Transliteration::Init(), compares bytes without it.
std::unique_ptr<StringCollator> CreateStringCollator(std::string const & locale);

struct LocalizedUnits
{
  std::string m_low;
  std::string m_high;
};

extern std::string GetLocalizedTypeName(std::string const & type);
extern std::string GetLocalizedBrandName(std::string const & brand);
extern std::string GetLocalizedString(std::string const & key);
extern std::string GetCurrencySymbol(std::string const & currencyCode);
extern std::string GetLocalizedMyPositionBookmarkName();

extern LocalizedUnits const & GetLocalizedDistanceUnits();
extern LocalizedUnits const & GetLocalizedAltitudeUnits();

extern std::string const & GetLocalizedSpeedUnits(measurement_utils::Units units);
extern std::string const & GetLocalizedSpeedUnits();
}  // namespace platform
