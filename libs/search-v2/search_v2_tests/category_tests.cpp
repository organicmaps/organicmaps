#include "testing/testing.hpp"

#include "search-v2/category_set.hpp"

#include "indexer/classificator.hpp"
#include "indexer/classificator_loader.hpp"
#include "indexer/feature_data.hpp"
#include "indexer/search_string_utils.hpp"

#include "base/stl_helpers.hpp"

#include <string>
#include <utility>
#include <vector>

namespace search_v2_tests
{
namespace
{
search::v2::CategoryContext MakeCategoryContext(std::string const & language)
{
  search::v2::CategoryContext ctx;
  ctx.SetLocales(language);
  return ctx;
}

// The categories of a token in the names of the locales of a query in the language: English and that language.
auto GetTypes(std::string const & token, std::string const & language = {})
{
  return MakeCategoryContext(language).GetSearchTypes(search::NormalizeAndSimplifyString(token));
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
  { return MakeCategoryContext(language).GetFuzzySearchTypes(search::NormalizeAndSimplifyString(token), dfaCache); };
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

// An emoji with modifiers names the category of its first codepoint. A word does not name the category of its
// first letter: "e" is a word of "e-Waste".
UNIT_TEST(SearchV2_CategoryEmoji)
{
  classificator::Load();
  auto const & cl = classif();

  auto const hotel = cl.GetIndexForType(cl.GetTypeByPath({"tourism", "hotel"}));
  // The hotel emoji, alone and with a modifier after it.
  TEST(base::IsExist(GetTypes("\U0001F3E8"), hotel), ());
  TEST(base::IsExist(GetTypes("\U0001F3E8\U0001F3FB"), hotel), ());

  // The envelope is the post office, and no word of a query is: "us", a house number "2709".
  auto const postOffice = cl.GetIndexForType(cl.GetTypeByPath({"amenity", "post_office"}));
  TEST(base::IsExist(GetTypes("\u2709"), postOffice), ());
  for (auto const * token : {"us", "university", "u", "2709"})
    TEST(!base::IsExist(GetTypes(token), postOffice), (token));

  auto const appliances = cl.GetIndexForType(cl.GetTypeByPath({"recycling", "small_appliances"}));
  TEST(base::IsExist(GetTypes("e"), appliances), ());
  for (auto const * token : {"europe", "edmond", "émerainville"})
    TEST(!base::IsExist(GetTypes(token), appliances), (token));
}

// How the category tokens of a query name the category of a feature: the words of the name of which they are the
// biggest part, of all its words.
UNIT_TEST(SearchV2_CategoryNameMatch)
{
  using namespace search::v2;
  classificator::Load();
  auto const & cl = classif();
  SettingsHandle const settings(GetBuiltinSettings());

  using Match = std::pair<size_t, size_t>;
  // @param[in] tokens  The bits of the query tokens which the parse gives to the category.
  auto const match = [&](std::string const & query, Tokenizer::TokensMask tokens, std::vector<std::string> const & type,
                         std::string const & language = {})
  {
    Tokenizer tokenizer(settings);
    TEST(tokenizer.Set(query), (query));
    feature::TypesHolder types;
    types.Add(cl.GetTypeByPath(type));
    auto const res = MakeCategoryContext(language).GetNameMatch(types, tokenizer, tokens, settings);
    return Match(res.m_matched, res.m_words);
  };

  // A name of one word, and the names of the categories above the type.
  TEST(match("parking ", 1, {"amenity", "parking"}) == Match(1, 1), ());
  TEST(match("aldi parking ", 2, {"amenity", "parking", "underground"}) == Match(1, 1), ());
  // A part of a name of several words, all of them in any order, the last one while it is typed.
  std::vector<std::string> const iceCream{"amenity", "ice_cream"};
  TEST(match("ice ", 1, iceCream) == Match(1, 2), ());
  TEST(match("ice cream ", 3, iceCream) == Match(2, 2), ());
  TEST(match("cream ice ", 3, iceCream) == Match(2, 2), ());
  TEST(match("ice cre", 3, iceCream) == Match(2, 2), ());
  // The tokens which the parse gives to the category only.
  TEST(match("ice cream ", 1, iceCream) == Match(1, 2), ());
  TEST(match("tap ", 1, {"man_made", "water_tap"}) == Match(1, 2), ());
  // The street type of an address is a part of a longer name: "place of worship" has two words, "of" is a stop word.
  TEST(match("3 place leon deubel ", 2, {"amenity", "place_of_worship"}) == Match(1, 2), ());
  TEST(match("place of worship ", 3, {"amenity", "place_of_worship"}) == Match(2, 2), ());
  std::vector<std::string> const parkingSpace{"amenity", "parking_space", "disabled"};
  TEST(match("3 place leon deubel ", 2, parkingSpace, "fr") == Match(1, 3), ());
  TEST(match("place de stationnement handicapé ", 7, parkingSpace, "fr") == Match(3, 3), ());
  // No name of the locales has the token, like the one of a misspelled token.
  TEST(match("3 place leon deubel ", 2, parkingSpace) == Match(0, 0), ());
  TEST(match("parkin ", 1, {"amenity", "parking"}) == Match(0, 0), ());
}

// The tokens which make whole category names of the query locales, @see RankingSignals::m_nameCategoryTokens: "hotel"
// names the cafe "Hotel" and asks for hotels, while "place" is a part of "place of worship" only.
UNIT_TEST(SearchV2_WholeCategoryTokens)
{
  using namespace search::v2;
  classificator::Load();
  SettingsHandle const settings(GetBuiltinSettings());
  auto const whole = [&](std::string const & query, Tokenizer::TokensMask tokens, std::string const & language = {},
                         bool streets = false)
  {
    Tokenizer tokenizer(settings);
    TEST(tokenizer.Set(query), (query));
    return MakeCategoryContext(language).GetWholeTokens(tokenizer, tokens, settings, streets);
  };
  TEST_EQUAL(whole("hotel ", 0b1), 0b1, ());
  TEST_EQUAL(whole("hotel paris ", 0b11), 0b1, ());
  // A name of several words, its words in any order; a stop word goes with it.
  TEST_EQUAL(whole("ice cream ", 0b11), 0b11, ());
  TEST_EQUAL(whole("cream ice ", 0b11), 0b11, ());
  TEST_EQUAL(whole("place of worship ", 0b11), 0b11, ());
  // A part of a name only.
  TEST_EQUAL(whole("ice ", 0b1), 0, ());
  TEST_EQUAL(whole("place ", 0b1), 0, ());
  // The tokens of the mask only.
  TEST_EQUAL(whole("ice cream ", 0b01), 0, ());
  // No typos, the names of the query locales only.
  TEST_EQUAL(whole("hotell ", 0b1), 0, ());
  TEST_EQUAL(whole("кафе ", 0b1), 0, ());
  TEST_EQUAL(whole("кафе ", 0b1, "ru"), 0b1, ());
  // The names of the categories of the streets: a word of a street name, @see SearchContext::GetCategoryTokens.
  TEST_EQUAL(whole("herdecke hauptstraße ", 0b11, "de"), 0b10, ());
  TEST_EQUAL(whole("herdecke hauptstraße ", 0b11, "de", true /* streets */), 0b10, ());
  TEST_EQUAL(whole("hotel ", 0b1, {}, true /* streets */), 0, ());
}
}  // namespace search_v2_tests
