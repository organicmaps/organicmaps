#pragma once

#include "search-v2/poi_name_set.hpp"

#include "base/buffer_vector.hpp"
#include "base/string_utils.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>

namespace search::v2
{
// Returns indexes of the native category types which a normalized query token names in a name of the locales.
buffer_vector<uint32_t, 16> GetSearchCategoryTypes(strings::UniString const & token, CategoryLocales const & locales);
/// The locales of the category names of a query, like OM category search: English, the device language and
/// the input one.
CategoryLocales MakeCategoryLocales(std::string const & language, std::string const & deviceLanguage = {});

/// @return true if a word of a category name of the locales is the token, without typos.
bool IsCategoryToken(strings::UniString const & token, CategoryLocales const & locales);

/// The categories which have a name of the locales within OM's category typo policy of the token, with the
/// errors. The automaton of the token comes from the cache.
buffer_vector<std::pair<uint32_t, uint8_t>, 16> GetFuzzySearchCategoryTypes(strings::UniString const & token,
                                                                            CategoryLocales const & locales,
                                                                            LevenshteinDFACache & dfaCache);

/// The POIs of the categories of a token. A category of the places ("city", "island") has no features here: it
/// qualifies a place of a name, "Santa Fe city", @see Search::ProcessSample.
class CategorySet : public PoiNameSet
{
public:
  CategorySet(size_t tokenIdx, SearchContext const & ctx, CategoryLocales const & locales);

  void Load() override;
  uint64_t EstimateComplexity() override;
  bool NeedToProcess() const override;
  bool NamesPlace() const override { return !m_placeCategories.empty(); }

  /// The categories of the places which the token names in a locale of the query: a category word of another
  /// language is a word of the names, like "ville" of "Hôtel de Ville".
  buffer_vector<uint32_t, 16> const & GetPlaceCategories() const { return m_placeCategories; }

private:
  CategoryLocales m_locales;
  buffer_vector<uint32_t, 16> m_placeCategories;
};
}  // namespace search::v2
