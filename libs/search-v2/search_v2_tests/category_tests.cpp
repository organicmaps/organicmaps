#include "testing/testing.hpp"

#include "search-v2/category_set.hpp"

#include "indexer/classificator.hpp"
#include "indexer/classificator_loader.hpp"
#include "indexer/search_string_utils.hpp"

#include "base/stl_helpers.hpp"

namespace search_v2_tests
{
namespace
{
// The categories of a token in the names of the locales of a query in the language: English and that language.
auto GetTypes(std::string const & token, std::string const & language = {})
{
  return search::v2::GetSearchCategoryTypes(search::NormalizeAndSimplifyString(token),
                                            search::v2::MakeCategoryLocales(language));
}
}  // namespace

UNIT_TEST(SearchV2_NativeCuisineCategories)
{
  classificator::Load();
  auto const & cl = classif();

  auto const vegan = cl.GetIndexForType(cl.GetTypeByPath({"cuisine", "vegan"}));
  auto const pizza = cl.GetIndexForType(cl.GetTypeByPath({"cuisine", "pizza"}));
  TEST(base::IsExist(GetTypes("vegan"), vegan), ());
  TEST(base::IsExist(GetTypes("vegane", "de"), vegan), ());
  TEST(base::IsExist(GetTypes("веганская", "ru"), vegan), ());
  TEST(base::IsExist(GetTypes("pizza"), pizza), ());
  TEST(GetTypes("zzunlistedcuisine").empty(), ());
}

// Like OM category search, the names of English and the query language only: a category word of another language
// is a word of names, like "san" of Vietnamese "khách sạn" (hotel) in "San José".
UNIT_TEST(SearchV2_CategoriesOfQueryLocales)
{
  classificator::Load();
  auto const & cl = classif();

  auto const cafe = cl.GetIndexForType(cl.GetTypeByPath({"amenity", "cafe"}));
  auto const pharmacy = cl.GetIndexForType(cl.GetTypeByPath({"amenity", "pharmacy"}));
  auto const city = cl.GetIndexForType(cl.GetTypeByPath({"place", "city"}));

  TEST(base::IsExist(GetTypes("кафе", "ru"), cafe), ());
  TEST(GetTypes("кафе").empty(), ());
  TEST(GetTypes("кафе", "de").empty(), ());
  TEST(GetTypes("веганская").empty(), ());

  TEST(base::IsExist(GetTypes("apotheke", "de"), pharmacy), ());
  TEST(GetTypes("apotheke", "es").empty(), ());
  TEST(base::IsExist(GetTypes("farmacia", "es"), pharmacy), ());
  TEST(GetTypes("farmacia", "de").empty(), ());
  // English is always a locale of the query.
  TEST(base::IsExist(GetTypes("pharmacy", "de"), pharmacy), ());

  // The words of the names in other languages: a place qualifier of French and a hotel of Vietnamese.
  TEST(base::IsExist(GetTypes("ville", "fr"), city), ());
  TEST(GetTypes("ville").empty(), ());
  TEST(GetTypes("ville", "de").empty(), ());
  TEST(!GetTypes("san", "vi").empty(), ());
  TEST(GetTypes("san").empty(), ());
  TEST(GetTypes("san", "es").empty(), ());
  // A word of the category names of 7 languages, neither English nor German.
  TEST(GetTypes("la").empty(), ());
  TEST(GetTypes("la", "de").empty(), ());
}

UNIT_TEST(SearchV2_MultiwordCuisineCategories)
{
  classificator::Load();
  auto const & cl = classif();

  auto const check = [&cl](char const * first, char const * second, char const * cuisine)
  {
    auto const type = cl.GetIndexForType(cl.GetTypeByPath({"cuisine", cuisine}));
    for (auto const * token : {first, second})
    {
      auto const types = GetTypes(token);
      TEST(base::IsExist(types, type), (token, types));
    }
  };
  // The second tokens also name ordinary categories. Both cuisine tokens must remain searchable.
  check("bubble", "tea", "bubble_tea");
  check("steak", "house", "steak_house");
  auto const types = GetTypes("tea");
  auto const teaShop = cl.GetIndexForType(cl.GetTypeByPath({"shop", "tea"}));
  TEST(base::IsExist(types, teaShop), (types));
}
UNIT_TEST(SearchV2_CategoryTypos)
{
  classificator::Load();
  auto const & cl = classif();

  auto const transport = cl.GetIndexForType(cl.GetTypeByPath({"railway", "station", "subway"}));
  auto const has = [](auto const & types, uint32_t type, uint8_t errors)
  { return base::IsExist(types, std::pair{type, errors}); };
  search::v2::LevenshteinDFACache dfaCache;
  auto const fuzzy = [&dfaCache](std::string const & token, std::string const & language = {})
  {
    return search::v2::GetFuzzySearchCategoryTypes(search::NormalizeAndSimplifyString(token),
                                                   search::v2::MakeCategoryLocales(language), dfaCache);
  };
  // One typo in a long token, none in a short one: "cafe" must not be "care".
  TEST(has(fuzzy("transpurt"), transport, 1), ());
  TEST(fuzzy("care").empty(), ());
  // Like OM category search, the names of the locales of the query: English and the language of the input.
  TEST(!has(fuzzy("транспурт"), transport, 1), ());
  TEST(!has(fuzzy("транспурт", "de"), transport, 1), ());
  TEST(has(fuzzy("транспурт", "ru"), transport, 1), ());

  // The private pools have a category of their own which no query names.
  auto const pool = cl.GetIndexForType(cl.GetTypeByPath({"leisure", "swimming_pool"}));
  auto const privatePool = cl.GetIndexForType(cl.GetTypeByPath({"leisure", "swimming_pool", "private"}));
  auto const types = GetTypes("pool");
  TEST(base::IsExist(types, pool), (types));
  TEST(!base::IsExist(types, privatePool), (types));
}

// A query is a category one by the words of the category names of its locales, @see Search::m_categoryQuery.
UNIT_TEST(SearchV2_CategoryTokens)
{
  classificator::Load();
  auto const isCategory = [](std::string const & token, std::string const & language = {})
  {
    return search::v2::IsCategoryToken(search::NormalizeAndSimplifyString(token),
                                       search::v2::MakeCategoryLocales(language));
  };
  // The words of the names of the categories and of the cuisines.
  for (auto const * token : {"cafe", "ice", "cream", "pizza"})
    TEST(isCategory(token), (token));
  // No typos.
  TEST(!isCategory("cafx"), ());
  TEST(!isCategory("cafes"), ());
  // The names of the locales of the query only.
  TEST(!isCategory("кафе"), ());
  TEST(!isCategory("кафе", "de"), ());
  TEST(isCategory("кафе", "ru"), ());
  TEST(!isCategory("kirche", "fr"), ());
  TEST(isCategory("kirche", "de"), ());
}
}  // namespace search_v2_tests
