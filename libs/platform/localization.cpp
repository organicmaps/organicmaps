#include "platform/localization.hpp"

#include "base/assert.hpp"
#include "base/checked_cast.hpp"
#include "base/logging.hpp"

#include <unicode/ucol.h>

#include <string>

namespace platform
{
namespace
{
enum class MeasurementType
{
  Distance,
  Speed,
  Altitude
};

LocalizedUnits const & GetLocalizedUnits(measurement_utils::Units units, MeasurementType measurementType)
{
  static LocalizedUnits const lengthImperial = {GetLocalizedString("ft"), GetLocalizedString("mi")};
  static LocalizedUnits const lengthMetric = {GetLocalizedString("m"), GetLocalizedString("km")};

  static LocalizedUnits const speedImperial = {GetLocalizedString("ft"), GetLocalizedString("miles_per_hour")};
  static LocalizedUnits const speedMetric = {GetLocalizedString("m"), GetLocalizedString("kilometers_per_hour")};

  switch (measurementType)
  {
  case MeasurementType::Distance:
  case MeasurementType::Altitude:
    switch (units)
    {
    case measurement_utils::Units::Imperial: return lengthImperial;
    case measurement_utils::Units::Metric: return lengthMetric;
    }
    break;
  case MeasurementType::Speed:
    switch (units)
    {
    case measurement_utils::Units::Imperial: return speedImperial;
    case measurement_utils::Units::Metric: return speedMetric;
    }
  }
  UNREACHABLE();
}
}  // namespace

StringCollator::StringCollator(std::string const & locale) : m_collator(nullptr, ucol_close)
{
  UErrorCode status = U_ZERO_ERROR;
  m_collator.reset(ucol_open(locale.c_str(), &status));
  if (U_SUCCESS(status))
    ucol_setAttribute(m_collator.get(), UCOL_NUMERIC_COLLATION, UCOL_ON, &status);
  if (U_FAILURE(status))
  {
    // Android may fail to unpack the ICU data when storage is full.
    LOG(LWARNING, ("Cannot create collator for", locale, u_errorName(status)));
    m_collator.reset();
  }
}

bool StringCollator::operator()(std::string_view lhs, std::string_view rhs) const
{
  if (!m_collator)
    return lhs < rhs;

  UErrorCode status = U_ZERO_ERROR;
  auto const result = ucol_strcollUTF8(m_collator.get(), lhs.data(), base::asserted_cast<int32_t>(lhs.size()),
                                       rhs.data(), base::asserted_cast<int32_t>(rhs.size()), &status);
  ASSERT(U_SUCCESS(status), (u_errorName(status)));
  return result == UCOL_LESS;
}

LocalizedUnits const & GetLocalizedDistanceUnits()
{
  return GetLocalizedUnits(measurement_utils::GetMeasurementUnits(), MeasurementType::Distance);
}

LocalizedUnits const & GetLocalizedAltitudeUnits()
{
  return GetLocalizedUnits(measurement_utils::GetMeasurementUnits(), MeasurementType::Altitude);
}

std::string const & GetLocalizedSpeedUnits(measurement_utils::Units units)
{
  return GetLocalizedUnits(units, MeasurementType::Speed).m_high;
}

std::string const & GetLocalizedSpeedUnits()
{
  return GetLocalizedSpeedUnits(measurement_utils::GetMeasurementUnits());
}
}  // namespace platform
