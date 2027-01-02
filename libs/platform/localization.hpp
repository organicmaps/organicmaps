#pragma once

#include "platform/measurement_utils.hpp"

#include <memory>
#include <string>
#include <string_view>

struct UCollator;

namespace platform
{
/// Compares digit runs as integers, so "Day 2" < "Day 10" and "1.5" < "1.25".
/// Requires Transliteration::Init(). Uses byte order if the ICU data is unavailable.
class StringCollator
{
public:
  explicit StringCollator(std::string const & locale);
  bool operator()(std::string_view lhs, std::string_view rhs) const;

private:
  std::unique_ptr<UCollator, void (*)(UCollator *)> m_collator;
};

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
