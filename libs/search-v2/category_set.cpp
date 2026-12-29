#include "search-v2/category_set.hpp"

#include "indexer/categories_holder.hpp"
#include "indexer/classificator.hpp"
#include "indexer/feature_data.hpp"
#include "indexer/ftypes_matcher.hpp"
#include "indexer/search_string_utils.hpp"

#include "base/checked_cast.hpp"
#include "base/dfa_helpers.hpp"
#include "base/stl_helpers.hpp"

#include <algorithm>
#include <string_view>

namespace search::v2
{
namespace
{
// The only name of a type which categories.txt keeps out of search, like the private swimming pools.
std::string_view constexpr kNotSearchable = "DoNotMatchThisType";

bool IsSearchable(CategoriesHolder const & categories, uint32_t type)
{
  bool searchable = true;
  categories.ForEachNameByType(type, [&](auto const & name) { searchable = !name.m_name.starts_with(kNotSearchable); });
  return searchable;
}

// The types of the subtrees of the categories, as the index keeps them, @see CategoriesHolder::GetCategoryType.
/// @todo OM category search does not take the categories under a category: a type with its own entry in
/// categories.txt has its own names only, so "nadstrešnica" finds the shelters without the huts and
/// ProcessorTest_SerbianShelters fails with search v2. The subtrees are needed by the place qualifiers ("town" of
/// "Old Town, Portland" is a capital, the real-map test US_Address_ExtraTokens) and by a word of the category above
/// next to a word of the category: without them "станция метро" finds only the stations of both types (7 first
/// results of the spbx benchmark set are farther stations), the subway is "метро" only in Russian and in 21 more
/// languages. Take a category under only when another token of the query names it?
template <class Types>
void AddSubtrees(CategoriesHolder const & categories, Types const & types, buffer_vector<uint32_t, 16> & indexedTypes)
{
  auto const & cl = classif();
  for (auto const type : types)
  {
    cl.ForEachInSubtree([&](uint32_t descendant)
    {
      if (categories.IsTypeExist(descendant) && IsSearchable(categories, descendant))
        indexedTypes.push_back(cl.GetIndexForType(descendant));
    }, type);
  }
}

// Calls fn(type, errors) for the categories which have a name of the locales accepted by the automaton of a
// token, @see BuildLevenshteinDFA_Category.
template <class Locales, class Fn>
void ForEachFuzzyCategory(CategoriesHolder const & categories, strings::LevenshteinDFA const & dfa,
                          Locales const & locales, Fn && fn)
{
  auto const visit = [&](auto && self, auto const & node, auto state) -> void
  {
    if (state.Accepts())
      node.GetValues().ForEach([&](uint32_t type) { fn(type, state.ErrorsMade()); });
    node.ForEachMove([&](strings::UniChar c, auto child)
    {
      auto next = state;
      next.Move(c);
      strings::DFAMove(next, child.GetLabel());
      if (!next.Rejects())
        self(self, child, next);
    });
  };
  // The first edge selects a language; it is not part of the category token.
  categories.GetNameToTypesTrie().GetRootIterator().ForEachMove([&](strings::UniChar locale, auto child)
  {
    if (std::find(locales.begin(), locales.end(), static_cast<int8_t>(locale)) == locales.end())
      return;
    auto state = dfa.Begin();
    strings::DFAMove(state, child.GetLabel());
    if (!state.Rejects())
      visit(visit, child, state);
  });
}
}  // namespace

CategoryContext::CategoryContext()
  : m_locales{CategoriesHolder::kEnglishCode}
  , m_categories(GetDefaultCategories())
  , m_cuisines(GetDefaultCuisineCategories())
  , m_isStreet(ftypes::IsStreetOrSquareChecker::Instance())
  , m_isPlace(ftypes::IsPlaceChecker::Instance())
  , m_isSuburb(ftypes::IsSuburbChecker::Instance())
{}

void CategoryContext::SetLocales(std::string const & language, std::string const & deviceLanguage)
{
  m_locales = {CategoriesHolder::kEnglishCode};
  for (auto const * locale : {&deviceLanguage, &language})
  {
    auto const code = CategoriesHolder::MapLocaleToInteger(*locale);
    if (code != CategoriesHolder::kUnsupportedLocaleCode && !base::IsExist(m_locales, code))
      m_locales.push_back(code);
  }
}

buffer_vector<uint32_t, 16> CategoryContext::GetSearchTypes(strings::UniString const & token) const
{
  buffer_vector<uint32_t, 16> indexedTypes;
  auto const collect = [&](CategoriesHolder const & categories)
  {
    buffer_vector<uint32_t, 16> types;
    // A category word of another language is a word of names, like "san" of Vietnamese "khách sạn" in "San José".
    for (auto const locale : m_locales)
      categories.ForEachTypeByName(locale, token, [&](uint32_t type) { types.push_back(type); });
    // Like OM category search, match emoji with modifiers by their first codepoint. A letter is no emoji: "e" of
    // the English "e-Waste" is not the category of every word which starts with it.
    if (token.size() > 1 && token[0] > 0x7F)
      categories.ForEachTypeByName(CategoriesHolder::kEnglishCode, strings::UniString(1, token[0]),
                                   [&](uint32_t type) { types.push_back(type); });
    base::SortUnique(types);
    AddSubtrees(categories, types, indexedTypes);
  };
  collect(m_categories);
  // Keep both interpretations of a token: "tea" must match shop-tea and cuisine-bubble_tea.
  collect(m_cuisines);
  base::SortUnique(indexedTypes);
  return indexedTypes;
}

buffer_vector<uint32_t, 16> CategoryContext::GetIndexedTypes(std::vector<uint32_t> const & types) const
{
  buffer_vector<uint32_t, 16> indexedTypes;
  AddSubtrees(m_categories, types, indexedTypes);
  base::SortUnique(indexedTypes);
  return indexedTypes;
}

CategoryNameMatch CategoryContext::GetNameMatch(feature::TypesHolder const & types, Tokenizer const & query,
                                                Tokenizer::TokensMask tokens, SettingsHandle const & settings) const
{
  CategoryNameMatch best;
  for (auto const * categories : {&m_categories, &m_cuisines})
  {
    for (auto type : types)
    {
      for (uint8_t level = ftype::GetLevel(type); level > 0; --level)
      {
        ftype::TruncValue(type, level);
        categories->ForEachNameByType(type, [&](CategoriesHolder::Category::Name const & name)
        {
          if (!base::IsExist(m_locales, name.m_locale))
            return;
          Tokens const words(settings, name.m_name);
          size_t const matched = query.GetTokensOf(words, tokens);
          // The bigger part of a name; of the equal parts, the one of the longer name.
          size_t const lhs = matched * std::max<size_t>(best.m_words, 1);
          size_t const rhs = best.m_matched * words.GetCount();
          if (matched > 0 && (lhs > rhs || (lhs == rhs && words.GetCount() > best.m_words)))
            best = {base::asserted_cast<uint8_t>(matched), base::asserted_cast<uint8_t>(words.GetCount())};
        });
      }
    }
  }
  return best;
}

Tokenizer::TokensMask CategoryContext::GetWholeTokens(Tokenizer const & query, Tokenizer::TokensMask tokens,
                                                      SettingsHandle const & settings, bool streets) const
{
  // The tokens of the mask which are the words of a name, one by one: none when a word of it is not in the query.
  auto const getWhole = [&](std::string const & name)
  {
    Tokens const words(settings, name);
    Tokenizer::TokensMask whole = 0;
    for (size_t j = 0; j < words.GetCount(); ++j)
    {
      Tokenizer::TokensMask word = 0;
      for (size_t i = 0; i < query.GetCount() && word == 0; ++i)
      {
        auto const & token = query.GetToken(i);
        if ((tokens >> i & 1) != 0 &&
            (query.IsPrefix(i) ? strings::StartsWith(words.GetToken(j), token) : words.GetToken(j) == token))
          word = Tokenizer::TokensMask{1} << i;
      }
      if (word == 0)
        return Tokenizer::TokensMask{0};
      whole |= word;
    }
    return whole;
  };

  Tokenizer::TokensMask result = 0;
  for (size_t i = 0; i < query.GetCount(); ++i)
  {
    if ((tokens >> i & 1) == 0)
      continue;
    for (auto const * categories : {&m_categories, &m_cuisines})
    {
      for (auto const locale : m_locales)
      {
        categories->ForEachTypeByName(locale, query.GetToken(i), [&](uint32_t type)
        {
          // The types of the streets of the index, @see generator's SearchFeatureClassifier::GetFeatureGroup.
          if (streets && !m_isStreet(type))
            return;
          categories->ForEachNameByType(type, [&](CategoriesHolder::Category::Name const & name)
          {
            if (base::IsExist(m_locales, name.m_locale))
              result |= getWhole(name.m_name);
          });
        });
      }
    }
  }
  return result;
}

buffer_vector<std::pair<uint32_t, uint8_t>, 16> CategoryContext::GetFuzzySearchTypes(
    strings::UniString const & token, LevenshteinDFACache & dfaCache) const
{
  buffer_vector<std::pair<uint32_t, uint8_t>, 16> result;
  if (GetMaxErrorsForToken_Category(token.size()) == 0)
    return result;

  // One automaton of the token for both lists of the categories, and for the next query with the token.
  auto const dfa = dfaCache.GetCategory(token);
  for (auto const * categories : {&m_categories, &m_cuisines})
  {
    ForEachFuzzyCategory(*categories, *dfa, m_locales, [&](uint32_t type, uint8_t errors)
    {
      buffer_vector<uint32_t, 16> indexedTypes;
      AddSubtrees(*categories, std::array{type}, indexedTypes);
      for (auto const indexed : indexedTypes)
        result.emplace_back(indexed, errors);
    });
  }
  // Several translations may reach the same category: keep it once, with the fewest errors.
  std::sort(result.begin(), result.end());
  result.erase(std::unique(result.begin(), result.end(), base::EqualsBy(&std::pair<uint32_t, uint8_t>::first)),
               result.end());
  return result;
}

bool CategoryContext::IsPlace(uint32_t type) const
{
  return !m_isStreet(type) && (m_isPlace(type) || m_isSuburb(type));
}

CategorySet::CategorySet(size_t tokenIdx, SearchContext const & ctx, CategoryContext const & categoryCtx)
  : PoiNameSet(tokenIdx, ctx)
  , m_categoryCtx(categoryCtx)
{
  m_predicateId = PredicateT::CATEGORY;
}

void CategorySet::AddPois(SearchContextFull const & ctx, uint32_t indexedType, uint8_t errors, Data & ids)
{
  auto const & index = ctx.m_categoryIndex;
  auto const token = strings::ToUtf8(FeatureTypeToString(indexedType));
  index.ForEachData(index.TokenSearch(token).m_range,
                    [&](auto const & range) { ids.AddRangeWithErrors(range, errors); });
}

void CategorySet::Load()
{
  if (m_loaded)
    return;

  auto const types = m_categoryCtx.GetSearchTypes(GetToken());
  for (auto const type : types)
    AddPois(GetContext(), type, 0 /* errors */, m_IDs);
  // Like OM category search, a typo only when no category has the token, in a name of a locale of the query.
  if (m_IDs.empty())
    for (auto const & [type, errors] : m_categoryCtx.GetFuzzySearchTypes(GetToken(), GetContext().GetDFACache()))
      AddPois(GetContext(), type, errors, m_IDs);

  m_IDs.Normalize();
  FilterFeatureIds([&](CommonID id) { return GetContext().IsFeatureAvailable(GetResultType(), id); });

  // Only a category of the places qualifies.
  auto const & cl = classif();
  for (auto const category : types)
    if (m_categoryCtx.IsPlace(cl.GetTypeForIndex(category)))
      m_placeCategories.push_back(category);
  m_loaded = true;
}

uint64_t CategorySet::EstimateComplexity()
{
  Load();
  // A qualifier of the places stays among the interpretations of the token without its own POIs.
  return std::max<uint64_t>(m_IDs.size(), m_placeCategories.empty() ? 0 : 1);
}

bool CategorySet::NeedToProcess() const
{
  return !m_IDs.empty() || !m_placeCategories.empty();
}
}  // namespace search::v2
