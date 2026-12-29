#pragma once

#include "search-v2/poi_name_set.hpp"

#include "indexer/ftypes_matcher.hpp"

#include "base/buffer_vector.hpp"
#include "base/string_utils.hpp"

#include <string>
#include <vector>

class CategoriesHolder;

namespace search::v2
{
/// The category names of the locales of a query and the checkers of the types of the categories: one for all the
/// category sets of a search.
class CategoryContext
{
public:
  CategoryContext();

  /// Sets the locales of the category names of a query, like OM category search: English, the device language and
  /// the input one.
  void SetLocales(std::string const & language, std::string const & deviceLanguage = {});

  /// @return The indexes of the native category types which a normalized query token names in a name of the locales.
  buffer_vector<uint32_t, 16> GetSearchTypes(strings::UniString const & token) const;
  /// The categories which have a name of the locales within OM's category typo policy of the token, with the
  /// errors. The automaton of the token comes from the cache.
  buffer_vector<std::pair<uint32_t, uint8_t>, 16> GetFuzzySearchTypes(strings::UniString const & token,
                                                                      LevenshteinDFACache & dfaCache) const;

  /// @return The indexes of the native category types of the classifier types and of the types under them.
  buffer_vector<uint32_t, 16> GetIndexedTypes(std::vector<uint32_t> const & types) const;

  /// @return How the tokens of the query name a category of the types in a name of the locales, the name which they
  /// have the biggest part of. A category of a type has the names of the categories above it too: a token of
  /// "parking" finds an underground one. No words when no name has the tokens, like the one of a misspelled token.
  CategoryNameMatch GetNameMatch(feature::TypesHolder const & types, Tokenizer const & query,
                                 Tokenizer::TokensMask tokens, SettingsHandle const & settings) const;

  /// @return The tokens of the mask which make whole category names of the locales, without typos, by their bits:
  /// "ice cream" names the category "Ice Cream", while "place" is a part of "Place of Worship" only.
  /// @param[in] streets  The names of the categories of the streets only: "hauptstraße" of the roads in German.
  Tokenizer::TokensMask GetWholeTokens(Tokenizer const & query, Tokenizer::TokensMask tokens,
                                       SettingsHandle const & settings, bool streets = false) const;

  /// @return true for a category of the places, which qualifies a place of a name: "Santa Fe city". A category of
  /// the streets is a street type of their names instead ("Santa Fe st"), @see Settings::IsStreetType, and a square
  /// is a street.
  bool IsPlace(uint32_t type) const;

private:
  /// The codes of the locales of CategoriesHolder.
  buffer_vector<int8_t, 3> m_locales;

  CategoriesHolder const & m_categories;
  CategoriesHolder const & m_cuisines;
  ftypes::IsStreetOrSquareChecker const & m_isStreet;
  ftypes::IsPlaceChecker const & m_isPlace;
  ftypes::IsSuburbChecker const & m_isSuburb;
};

/// The POIs of the categories of a token. A category of the places ("city", "island") has no features here: it
/// qualifies a place of a name, "Santa Fe city", @see Search::ProcessSample.
class CategorySet : public PoiNameSet
{
public:
  CategorySet(size_t tokenIdx, SearchContext const & ctx, CategoryContext const & categoryCtx);

  void Load() override;
  uint64_t EstimateComplexity() override;
  bool NeedToProcess() const override;
  bool NamesPlace() const override { return !m_placeCategories.empty(); }

  /// Adds the POIs of a native category type of the index to ids.
  static void AddPois(SearchContextFull const & ctx, uint32_t indexedType, uint8_t errors, Data & ids);

  /// The categories of the places which the token names in a locale of the query: a category word of another
  /// language is a word of the names, like "ville" of "Hôtel de Ville".
  buffer_vector<uint32_t, 16> const & GetPlaceCategories() const { return m_placeCategories; }

private:
  CategoryContext const & m_categoryCtx;
  buffer_vector<uint32_t, 16> m_placeCategories;
};
}  // namespace search::v2
