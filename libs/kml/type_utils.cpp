#include "kml/type_utils.hpp"
#include "kml/types.hpp"

#include "indexer/classificator.hpp"
#include "indexer/feature_utils.hpp"

#include "platform/localization.hpp"
#include "platform/preferred_languages.hpp"

#include "coding/string_utf8_multilang.hpp"

#include "geometry/mercator.hpp"

#include "base/string_utils.hpp"

#include <algorithm>
#include <limits>

namespace kml
{
bool IsEqual(m2::PointD const & lhs, m2::PointD const & rhs)
{
  return lhs.EqualDxDy(rhs, kMwmPointAccuracy);
}

bool IsEqual(geometry::PointWithAltitude const & lhs, geometry::PointWithAltitude const & rhs)
{
  return AlmostEqualAbs(lhs, rhs, kMwmPointAccuracy);
}

bool IsSameTrackPoint(m2::PointD const & lhs, m2::PointD const & rhs)
{
  return IsEqual(lhs, m2::PointD{mercator::NearestWrapX(rhs.x, lhs.x), rhs.y});
}

std::string GetPreferredBookmarkStr(LocalizableString const & name, std::string const & languageNorm,
                                    feature::RegionData const * region)
{
  if (name.empty())
    return {};
  if (name.size() == 1)
    return name.begin()->second;

  // Export preserves the full int_name, which feature-name rendering can shorten at a comma.
  if (!region && languageNorm == StringUtf8Multilang::GetLangByCode(kDefaultLangCode))
    return std::string{GetStringForExport(name)};

  StringUtf8Multilang nameMultilang;
  for (auto const & pair : name)
    nameMultilang.AddString(pair.first, pair.second);

  if (region)
  {
    feature::NameParamsOut out;
    feature::GetReadableName({nameMultilang, *region, languageNorm, false /* allowTranslit */}, out);
    if (!out.primary.empty())
      return std::string(out.primary);
  }
  else
  {
    std::string_view preferredName;
    if (feature::GetPreferredName(nameMultilang, StringUtf8Multilang::GetLangIndex(languageNorm), preferredName))
      return std::string(preferredName);
  }

  // Keep the value visible when neither the device nor region languages are present.
  return std::string{GetStringForExport(name)};
}

std::string GetLocalizedFeatureType(std::vector<uint32_t> const & types)
{
  if (types.empty())
    return {};

  return platform::GetLocalizedTypeName(classif().GetReadableObjectName(types.front()));
}

std::string GetPreferredBookmarkName(BookmarkData const & bmData, std::string_view languageOrig,
                                     feature::RegionData const * region)
{
  auto const languageNorm = languages::Normalize(languageOrig);
  for (auto const * names : {&bmData.m_customName, &bmData.m_name})
  {
    auto name = GetPreferredBookmarkStr(*names, languageNorm, region);
    if (!std::ranges::all_of(name, strings::IsASCIISpace<char>))
      return name;
  }
  return GetLocalizedFeatureType(bmData.m_featureTypes);
}

std::string_view GetStringForExport(LocalizableString const & lstr)
{
  // Rank of a language in the export priority list, the lowest one wins.
  auto const rank = [](int8_t lang)
  {
    // alt_name/old_name are OSM pseudo-names, not translations: an old name is worse than any
    // real one, so push both behind every language instead of letting their codes (53/55) win
    // over kk/mr/et/ku/mn/mk/lv/hi (56..63).
    int constexpr kPseudoNamePenalty = StringUtf8Multilang::kMaxSupportedLanguages;
    switch (lang)
    {
    case kDefaultLangCode: return 0;
    case StringUtf8Multilang::kInternationalCode: return 1;
    case StringUtf8Multilang::kEnglishCode: return 2;
    // Any other language is a deterministic last resort, ordered by its stable code.
    default: return 3 + lang + (StringUtf8Multilang::IsAltOrOldName(lang) ? kPseudoNamePenalty : 0);
    }
  };

  std::string_view best;
  int bestRank = std::numeric_limits<int>::max();
  for (auto const & [lang, value] : lstr)
    if (!value.empty())
      if (auto const r = rank(lang); r < bestRank)
        bestRank = r, best = value;

  return best;
}

}  // namespace kml
