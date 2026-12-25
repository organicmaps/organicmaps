#include "routing/opening_hours_serdes.hpp"

#include "base/assert.hpp"
#include "base/stl_helpers.hpp"

#include <chrono>

namespace
{
uint16_t GetCurrentYear()
{
  // UTC, because the local time needs std::localtime(), which is not thread-safe.
  auto const today = std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now());
  return static_cast<uint16_t>(static_cast<int>(std::chrono::year_month_day(today).year()));
}

osmoh::RuleSequence GetTwentyFourHourRule()
{
  osmoh::Timespan range;

  auto hm = range.GetStart().GetHourMinutes();
  hm.SetHours(osmoh::HourMinutes::THours(0));
  range.GetStart().SetHourMinutes(hm);

  hm = range.GetStart().GetHourMinutes();
  hm.SetHours(osmoh::HourMinutes::THours(24));
  range.GetEnd().SetHourMinutes(hm);

  osmoh::RuleSequence result;
  result.SetTimes({range});
  return result;
}

bool ShouldSkipYear(uint16_t startYear, uint16_t endYear, uint16_t currentYear)
{
  if (startYear > endYear)
    return true;  // Wrong data. |startYear| is later than |endYear|.

  // returns true if |startYear| and |endYear| are too old and false otherwise.
  return endYear < currentYear;
}

bool ShouldSkipYear(osmoh::YearRange const & range, uint16_t currentYear)
{
  return ShouldSkipYear(range.GetStart(), range.GetEnd(), currentYear);
}

bool ShouldSkipYear(osmoh::MonthdayRange const & range, uint16_t currentYear)
{
  auto const hasYear = range.GetStart().HasYear() && range.GetEnd().HasYear();
  if (!hasYear)
    return false;

  return ShouldSkipYear(range.GetStart().GetYear(), range.GetEnd().GetYear(), currentYear);
}

bool UselessModifier(osmoh::RuleSequence const & rule)
{
  return rule.GetModifier() != osmoh::RuleSequence::Modifier::Closed &&
         rule.GetModifier() != osmoh::RuleSequence::Modifier::Open;
}
}  // namespace

namespace routing
{
// OpeningHoursSerDes::Header ----------------------------------------------------------------------
bool OpeningHoursSerDes::Header::IsBinaryFeature(OpeningHoursSerDes::Header::Bits feature)
{
  switch (feature)
  {
  case Header::Bits::Off:
  case Header::Bits::Holiday: return true;
  default: return false;
  }
  UNREACHABLE();
}

// OpeningHoursSerDes ------------------------------------------------------------------------------
OpeningHoursSerDes::OpeningHoursSerDes() : m_currentYear(GetCurrentYear())
{
  uint32_t bit = 1;
  while (static_cast<Header::Bits>(bit) != Header::Bits::Max)
  {
    m_unsupportedFeatures.emplace_back(static_cast<Header::Bits>(bit));
    bit <<= 1U;
  }
}

OpeningHoursSerDes OpeningHoursSerDes::ForRouting()
{
  OpeningHoursSerDes res;
  res.Enable(OpeningHoursSerDes::Header::Bits::Year);
  res.Enable(OpeningHoursSerDes::Header::Bits::Month);
  res.Enable(OpeningHoursSerDes::Header::Bits::MonthDay);
  res.Enable(OpeningHoursSerDes::Header::Bits::WeekDay);
  res.Enable(OpeningHoursSerDes::Header::Bits::Hours);
  res.Enable(OpeningHoursSerDes::Header::Bits::Minutes);
  return res;
}

void OpeningHoursSerDes::Enable(OpeningHoursSerDes::Header::Bits bit)
{
  m_supportedFeatures.emplace_back(bit);
  auto const it = std::find(m_unsupportedFeatures.cbegin(), m_unsupportedFeatures.cend(), bit);
  if (it != m_unsupportedFeatures.cend())
    m_unsupportedFeatures.erase(it);
  base::SortUnique(m_supportedFeatures);
}

bool OpeningHoursSerDes::IsEnabled(OpeningHoursSerDes::Header::Bits bit) const
{
  bool const sup = base::IsExist(m_supportedFeatures, bit);
  bool const unsup = base::IsExist(m_unsupportedFeatures, bit);

  CHECK_NOT_EQUAL(sup, unsup, ());
  return sup;
}

OpeningHoursSerDes::Header OpeningHoursSerDes::CreateHeader(osmoh::RuleSequence const & rule) const
{
  Header header;
  for (auto const & supportedFeature : m_supportedFeatures)
  {
    if (ExistsFeatureInOpeningHours(supportedFeature, rule))
    {
      header.Set(supportedFeature);
      // We always store minutes if we have hours and vice versa. We divided them to have more
      // atomic serialization and deserialization.
      if (supportedFeature == Header::Bits::Hours)
        header.Set(Header::Bits::Minutes);
      if (supportedFeature == Header::Bits::Minutes)
        header.Set(Header::Bits::Hours);
    }
  }

  return header;
}

bool OpeningHoursSerDes::NotSupported(osmoh::RuleSequence const & rule)
{
  for (auto const unsupportedFeature : m_unsupportedFeatures)
    if (ExistsFeatureInOpeningHours(unsupportedFeature, rule))
      return true;

  return false;
}

bool OpeningHoursSerDes::ExistsFeatureInOpeningHours(Header::Bits feature, osmoh::RuleSequence const & rule) const
{
  switch (feature)
  {
  case Header::Bits::Year:
  {
    // 2019-2020 it is just |rule.HasYears()|
    // 2019 Apr - 2020 May - it is year in |osmoh::MonthDay| and |rule.HasYear()| == false.
    if (rule.HasYears())
      return true;

    for (auto const & monthRange : rule.GetMonths())
      if (monthRange.GetStart().HasYear() && monthRange.GetEnd().HasYear())
        return true;

    return false;
  }
  case Header::Bits::Month: return rule.HasMonths();
  case Header::Bits::MonthDay: return rule.HasMonthDay();
  case Header::Bits::WeekDay: return rule.GetWeekdays().HasWeekday();
  case Header::Bits::Hours:
  case Header::Bits::Minutes: return rule.HasTimes() || rule.IsTwentyFourHours();
  case Header::Bits::Off: return rule.GetModifier() == osmoh::RuleSequence::Modifier::Closed;
  case Header::Bits::Holiday: return rule.GetWeekdays().HasHolidays();
  case Header::Bits::Max: CHECK(false, ());
  }
  UNREACHABLE();
}

bool OpeningHoursSerDes::CheckSupportedFeatures() const
{
  if (IsEnabled(Header::Bits::MonthDay) && !IsEnabled(Header::Bits::Month))
    CHECK(false, ("Cannot use MonthDay without Month."));

  if (IsEnabled(Header::Bits::Hours) != IsEnabled(Header::Bits::Minutes))
    CHECK(false, ("Cannot use Hours without Minutes and vice versa."));

  return true;
}

std::vector<osmoh::RuleSequence> OpeningHoursSerDes::DecomposeOh(osmoh::OpeningHours const & oh)
{
  auto const apply = [&](auto & rules, auto const & ranges, auto const & rangeSetter)
  {
    if (ranges.empty())
      return;

    std::vector<osmoh::RuleSequence> originalRules = std::move(rules);
    if (originalRules.empty())
      originalRules.emplace_back();

    rules.clear();
    for (auto const & range : ranges)
    {
      auto const toDo = [&range, &rangeSetter](auto & rule) { rangeSetter(range, rule); };
      for (auto const & originalRule : originalRules)
      {
        auto rule = originalRule;
        toDo(rule);
        rules.emplace_back(std::move(rule));
      }
    }
  };

  std::vector<osmoh::RuleSequence> finalRules;
  for (auto const & rule : oh.GetRule())
  {
    std::vector<osmoh::RuleSequence> rules;

    if (rule.IsTwentyFourHours())
    {
      static auto const kTwentyFourHourRule = GetTwentyFourHourRule();
      finalRules.emplace_back(kTwentyFourHourRule);
      break;
    }

    // Ir rule has just modifier (opening hours: "closed") it is empty but has a useful modifier.
    if (rule.IsEmpty() && UselessModifier(rule))
      continue;

    bool badRule = false;
    apply(rules, rule.GetYears(), [&](osmoh::YearRange const & range, osmoh::RuleSequence & item)
    {
      if (ShouldSkipYear(range, m_currentYear))
        badRule = true;

      item.SetYears({range});
    });

    apply(rules, rule.GetMonths(), [&](osmoh::MonthdayRange const & range, osmoh::RuleSequence & item)
    {
      if (ShouldSkipYear(range, m_currentYear))
        badRule = true;

      item.SetMonths({range});
    });

    if (badRule)
      continue;

    // Weekday ranges and holidays are alternatives (a union): each spawns its
    // own single-selector rule. Overlaying a holiday onto a weekday rule would
    // make routing, which does not support the Holiday bit, drop the weekday
    // part together with the holiday in NotSupported(). The per-rule encoding
    // is unchanged; only the decomposition differs. ForRouting() omits the
    // Holiday bit, so holiday-only rules are filtered while weekday rules stay.
    std::vector<osmoh::Weekdays> daySelectors;
    for (auto const & range : rule.GetWeekdays().GetWeekdayRanges())
      daySelectors.emplace_back().SetWeekdayRanges({range});
    for (auto const & holiday : rule.GetWeekdays().GetHolidays())
      daySelectors.emplace_back().SetHolidays({holiday});
    apply(rules, daySelectors,
          [](osmoh::Weekdays const & weekdays, osmoh::RuleSequence & item) { item.SetWeekdays(weekdays); });

    apply(rules, rule.GetTimes(),
          [](osmoh::Timespan const & range, osmoh::RuleSequence & item) { item.SetTimes({range}); });

    apply(rules, std::vector<osmoh::RuleSequence::Modifier>{rule.GetModifier()},
          [](osmoh::RuleSequence::Modifier modifier, osmoh::RuleSequence & item) { item.SetModifier(modifier); });

    finalRules.insert(finalRules.end(), rules.begin(), rules.end());
  }

  std::vector<osmoh::RuleSequence> filteredRules;
  for (auto rule : finalRules)
  {
    if (NotSupported(rule))
      continue;

    filteredRules.emplace_back(std::move(rule));
  }

  return filteredRules;
}

bool OpeningHoursSerDes::HaveSameHeaders(std::vector<osmoh::RuleSequence> const & decomposedOhs) const
{
  CHECK(!decomposedOhs.empty(), ());
  Header const header = CreateHeader(decomposedOhs.front());
  for (auto const & oh : decomposedOhs)
    if (header != CreateHeader(oh))
      return false;

  return true;
}

uint8_t OpeningHoursSerDes::GetBitsNumber(Header::Bits type) const
{
  switch (type)
  {
  case Header::Bits::Year: return 8;  // store value such that 2000 + value equals to real year
  case Header::Bits::Month: return 4;
  case Header::Bits::MonthDay: return 5;
  case Header::Bits::WeekDay: return 3;
  case Header::Bits::Hours: return 5;
  case Header::Bits::Minutes: return 6;
  case Header::Bits::Off: return 1;
  case Header::Bits::Holiday: return 1;
  case Header::Bits::Max: UNREACHABLE();
  }
  UNREACHABLE();
}

bool OpeningHoursSerDes::CheckYearRange(osmoh::MonthDay::TYear start, osmoh::MonthDay::TYear end) const
{
  if (start < kYearBias || end < kYearBias)
    return false;

  // The wire stores year - kYearBias in a fixed-width field. Open-ended
  // selectors ("2020+") materialize as end year 9999, which must refuse
  // gracefully, not overflow.
  if (static_cast<unsigned>(end - kYearBias) >= (1U << GetBitsNumber(Header::Bits::Year)))
    return false;

  // Should be filtered after |DecomposeOh| method.
  CHECK(start <= end && end >= m_currentYear, (start, end, m_currentYear));
  return true;
}

bool OpeningHoursSerDes::IsTwentyFourHourRule(osmoh::RuleSequence const & rule) const
{
  static auto const kTwentyFourHourStart = osmoh::HourMinutes(osmoh::HourMinutes::THours(0));
  static auto const kTwentyFourHourEnd = osmoh::HourMinutes(osmoh::HourMinutes::THours(24));

  return rule.GetModifier() != osmoh::RuleSequence::Modifier::Closed && rule.GetYears().empty() &&
         rule.GetWeekdays().GetWeekdayRanges().empty() && rule.GetMonths().empty() && rule.GetTimes().size() == 1 &&
         rule.GetTimes().back().GetStart() == kTwentyFourHourStart &&
         rule.GetTimes().back().GetEnd() == kTwentyFourHourEnd;
}

std::vector<osmoh::RuleSequence> OpeningHoursSerDes::DecomposeAndValidate(osmoh::OpeningHours const & openingHours)
{
  CheckSupportedFeatures();

  auto decomposedRules = DecomposeOh(openingHours);
  if (decomposedRules.empty())
    return {};

  if (!m_serializeEverything && !HaveSameHeaders(decomposedRules))
    return {};

  if (decomposedRules.size() > kMaxRulesCount)
    return {};

  return decomposedRules;
}
}  // namespace routing
