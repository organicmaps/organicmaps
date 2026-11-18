#include "indexer/search_feature_names.hpp"

#include "indexer/brands_holder.hpp"
#include "indexer/feature.hpp"
#include "indexer/road_shields_parser.hpp"

#include "platform/platform.hpp"

#include "base/assert.hpp"
#include "base/file_name_utils.hpp"
#include "base/string_utils.hpp"

#include <fstream>
#include <utility>

namespace indexer
{
SynonymsHolder::SynonymsHolder() : SynonymsHolder(base::JoinPath(GetPlatform().ResourcesDir(), "synonyms.txt")) {}

SynonymsHolder::SynonymsHolder(std::string const & fPath)
{
  std::ifstream stream(fPath.c_str());

  std::string line;
  while (stream.good())
  {
    std::getline(stream, line);
    if (line.empty())
      continue;

    auto tokens = strings::Tokenize<std::string>(line, ":,");
    size_t const count = tokens.size();
    if (count > 1)
    {
      strings::Trim(tokens[0]);
      auto & vec = m_map[tokens[0]];
      vec.reserve(count - 1);

      for (size_t i = 1; i < count; ++i)
      {
        strings::Trim(tokens[i]);
        // For consistency, synonyms should not have any spaces.
        // For example, the hypothetical "Russia" -> "Russian Federation" mapping
        // would have the feature with name "Russia" match the request "federation". It would be wrong.
        CHECK(tokens[i].find_first_of(" \t") == std::string::npos, ());
        vec.push_back(std::move(tokens[i]));
      }
    }
  }
}

bool ForEachSearchAlias(FeatureType & feature, std::function<void(int8_t, std::string_view)> const & fn,
                        SynonymsHolder const * synonyms)
{
  auto const refs = ftypes::GetRoadShieldsNames(feature);
  for (auto const & ref : refs)
    fn(StringUtf8Multilang::kDefaultCode, ref);

  feature::TypesHolder const types(feature);
  if (ftypes::IsAirportChecker::Instance()(types))
  {
    auto const iata = feature.GetMetadata(feature::Metadata::FMD_AIRPORT_IATA);
    if (!iata.empty())
      fn(StringUtf8Multilang::kDefaultCode, iata);
  }

  auto const op = feature.GetMetadata(feature::Metadata::FMD_OPERATOR);
  if (!op.empty())
    fn(StringUtf8Multilang::kDefaultCode, op);

  auto const brand = feature.GetMetadata(feature::Metadata::FMD_BRAND);
  if (!brand.empty())
    ForEachLocalizedBrands(brand, [&](BrandsHolder::Brand::Name const & name) { fn(name.m_locale, name.m_name); });

  if (synonyms && SynonymsHolder::CanApply(types))
    feature.ForEachName([&](int8_t lang, std::string_view name) {
      synonyms->ForEach(std::string(name), [&](std::string const & alias) { fn(lang, alias); });
    }, false /* emptyLikeDefault */);

  return !refs.empty();
}
}  // namespace indexer
