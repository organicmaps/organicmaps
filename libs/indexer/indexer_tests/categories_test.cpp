#include "testing/testing.hpp"

#include "indexer/categories_holder.hpp"
#include "indexer/categories_index.hpp"
#include "indexer/classificator.hpp"

#include "generator/generator_tests_support/test_with_classificator.hpp"

#include "coding/reader.hpp"
#include "coding/string_utf8_multilang.hpp"

#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace categories_test
{
using namespace generator::tests_support;
using namespace indexer;
using namespace std;

char const g_testCategoriesTxt[] =
    "amenity-bench\n"
    "en:1bench|sit down|to sit\n"
    "de:2bank|auf die strafbank schicken\n"
    "zh-Hans:长凳\n"
    "zh-Hant:長板凳\n"
    "da:bænk\n"
    "\n"
    "place-village|place-hamlet\n"
    "en:village\n"
    "de:2dorf|4weiler";

struct Checker
{
  explicit Checker(size_t & count) : m_count(count) {}

  void operator()(CategoriesHolder::Category const & cat)
  {
    switch (m_count)
    {
    case 0:
    {
      TEST_EQUAL(cat.m_synonyms.size(), 8, ());
      TEST_EQUAL(cat.m_synonyms[0].m_locale, CategoriesHolder::MapLocaleToInteger("en"), ());
      TEST_EQUAL(cat.m_synonyms[0].m_name, "bench", ());
      TEST_EQUAL(cat.m_synonyms[0].m_prefixLengthToSuggest, 1, ());
      TEST_EQUAL(cat.m_synonyms[1].m_locale, CategoriesHolder::MapLocaleToInteger("en"), ());
      TEST_EQUAL(cat.m_synonyms[1].m_name, "sit down", ());
      TEST_EQUAL(cat.m_synonyms[1].m_prefixLengthToSuggest, 10, ());
      TEST_EQUAL(cat.m_synonyms[2].m_locale, CategoriesHolder::MapLocaleToInteger("en"), ());
      TEST_EQUAL(cat.m_synonyms[2].m_name, "to sit", ());
      TEST_EQUAL(cat.m_synonyms[3].m_locale, CategoriesHolder::MapLocaleToInteger("de"), ());
      TEST_EQUAL(cat.m_synonyms[3].m_name, "bank", ());
      TEST_EQUAL(cat.m_synonyms[3].m_prefixLengthToSuggest, 2, ());
      TEST_EQUAL(cat.m_synonyms[4].m_locale, CategoriesHolder::MapLocaleToInteger("de"), ());
      TEST_EQUAL(cat.m_synonyms[4].m_name, "auf die strafbank schicken", ());
      TEST_EQUAL(cat.m_synonyms[5].m_locale, CategoriesHolder::MapLocaleToInteger("zh_CN"), ());
      TEST_EQUAL(cat.m_synonyms[5].m_locale, CategoriesHolder::MapLocaleToInteger("zh_rCN"), ());
      TEST_EQUAL(cat.m_synonyms[5].m_locale, CategoriesHolder::MapLocaleToInteger("zh_HANS_CN"), ());
      TEST_EQUAL(cat.m_synonyms[5].m_locale, CategoriesHolder::MapLocaleToInteger("zh-Hans"), ());
      TEST_EQUAL(cat.m_synonyms[5].m_name, "长凳", ());
      TEST_EQUAL(cat.m_synonyms[6].m_locale, CategoriesHolder::MapLocaleToInteger("zh_TW"), ());
      TEST_EQUAL(cat.m_synonyms[6].m_locale, CategoriesHolder::MapLocaleToInteger("zh-MO"), ());
      TEST_EQUAL(cat.m_synonyms[6].m_locale, CategoriesHolder::MapLocaleToInteger("zh-rTW"), ());
      TEST_EQUAL(cat.m_synonyms[6].m_locale, CategoriesHolder::MapLocaleToInteger("zh_HANT_HK"), ());
      TEST_EQUAL(cat.m_synonyms[6].m_locale, CategoriesHolder::MapLocaleToInteger("zh_HK"), ());
      TEST_EQUAL(cat.m_synonyms[6].m_locale, CategoriesHolder::MapLocaleToInteger("zh-Hant"), ());
      TEST_EQUAL(cat.m_synonyms[6].m_name, "長板凳", ());
      TEST_EQUAL(cat.m_synonyms[7].m_locale, CategoriesHolder::MapLocaleToInteger("da"), ());
      TEST_EQUAL(cat.m_synonyms[7].m_name, "bænk", ());
      ++m_count;
    }
    break;
    case 1:
    case 2:
    {
      TEST_EQUAL(cat.m_synonyms.size(), 3, ());
      TEST_EQUAL(cat.m_synonyms[0].m_locale, CategoriesHolder::MapLocaleToInteger("en"), ());
      TEST_EQUAL(cat.m_synonyms[0].m_name, "village", ());
      TEST_EQUAL(cat.m_synonyms[1].m_locale, CategoriesHolder::MapLocaleToInteger("de"), ());
      TEST_EQUAL(cat.m_synonyms[1].m_name, "dorf", ());
      TEST_EQUAL(cat.m_synonyms[1].m_prefixLengthToSuggest, 2, ());
      TEST_EQUAL(cat.m_synonyms[2].m_locale, CategoriesHolder::MapLocaleToInteger("de"), ());
      TEST_EQUAL(cat.m_synonyms[2].m_name, "weiler", ());
      TEST_EQUAL(cat.m_synonyms[2].m_prefixLengthToSuggest, 4, ());
      ++m_count;
    }
    break;
    default: TEST(false, ("Too many categories"));
    }
  }

  size_t & m_count;
};

UNIT_CLASS_TEST(TestWithClassificator, LoadCategories)
{
  CategoriesHolder h(make_unique<MemReader>(g_testCategoriesTxt, sizeof(g_testCategoriesTxt) - 1));
  size_t count = 0;
  Checker f(count);
  h.ForEachCategory(f);
  TEST_EQUAL(count, 3, ());
}

UNIT_TEST(CategoriesHolder_NorwegianBokmal)
{
  auto const bokmal = CategoriesHolder::MapLocaleToInteger("nb");
  TEST_NOT_EQUAL(bokmal, CategoriesHolder::kUnsupportedLocaleCode, ());
  for (auto const locale : {"nb-NO", "nb_NO.UTF-8", "no", "no-NO", "no_NO"})
    TEST_EQUAL(CategoriesHolder::MapLocaleToInteger(locale), bokmal, (locale));
  TEST_EQUAL(CategoriesHolder::MapIntegerToLocale(bokmal), "nb", ());
  for (auto const locale : {"nn", "nn-NO", "non", "nog"})
    TEST_EQUAL(CategoriesHolder::MapLocaleToInteger(locale), CategoriesHolder::kUnsupportedLocaleCode, (locale));
}

UNIT_TEST(CategoriesHolder_Smoke)
{
  auto const & locales = CategoriesHolder::kLocales;
  for (size_t i = 0; i < locales.size(); ++i)
  {
    TEST_EQUAL(static_cast<int8_t>(i + 1), CategoriesHolder::MapLocaleToInteger(locales[i]), (locales[i]));
    TEST_EQUAL(CategoriesHolder::MapIntegerToLocale(i + 1), locales[i], ());
  }

  TEST_EQUAL(CategoriesHolder::MapIntegerToLocale(0), "", ());
  TEST_EQUAL(CategoriesHolder::MapIntegerToLocale(-1), "", ());
  TEST_EQUAL(CategoriesHolder::MapIntegerToLocale(locales.size() + 1), "", ());
}

// Android 14+ appends regional preferences to the locale as Unicode extensions, e.g.
// Locale.toString() == "zh_CN_#Hans-u-fw-mon" when the user picks Monday as the first day of the
// week. The "mon" value must not be matched as the Macau ("mo") region subtag, which would show
// Traditional Chinese categories to a Simplified Chinese user.
UNIT_TEST(CategoriesHolder_LocaleExtensions)
{
  auto const simplified = CategoriesHolder::kSimplifiedChineseCode;
  auto const traditional = CategoriesHolder::kTraditionalChineseCode;

  for (char const * locale : {"zh_CN_#u-fw-mon", "zh_CN_#Hans-u-fw-mon", "zh_CN_#Hans-u-fw-sun",
                              "zh_CN_#u-fw-mon-ms-metric-mu-celsius", "zh_CN_#Hans"})
    TEST_EQUAL(CategoriesHolder::MapLocaleToInteger(locale), simplified, (locale));

  for (char const * locale : {"zh_TW_#Hant-u-fw-mon", "zh_HK_#u-fw-mon", "zh_MO_#u-fw-sun"})
    TEST_EQUAL(CategoriesHolder::MapLocaleToInteger(locale), traditional, (locale));

  // Non-Chinese locales are unaffected by their extensions.
  TEST_EQUAL(CategoriesHolder::MapLocaleToInteger("en_UA_#u-fw-mon-ms-metric-mu-celsius"),
             CategoriesHolder::kEnglishCode, ());

  // Chinese variants are matched case-insensitively.
  TEST_EQUAL(CategoriesHolder::MapLocaleToInteger("ZH_TW"), traditional, ());
  TEST_EQUAL(CategoriesHolder::MapLocaleToInteger("ZH_CN"), simplified, ());

  // POSIX $LANG on Linux/Qt carries a charset suffix.
  TEST_EQUAL(CategoriesHolder::MapLocaleToInteger("zh_TW.UTF-8"), traditional, ());
  TEST_EQUAL(CategoriesHolder::MapLocaleToInteger("zh_CN.UTF-8"), simplified, ());
}

// Locales are matched by whole subtags, so a three-letter language is never mistaken for a
// two-letter one it happens to start with: Filipino ("fil") is not Finnish ("fi").
UNIT_TEST(CategoriesHolder_ThreeLetterLanguages)
{
  for (char const * locale : {"fil", "fil_PH", "fil-PH", "bem_ZM", "rof_TZ", "bgc_IN"})
    TEST_EQUAL(CategoriesHolder::MapLocaleToInteger(locale), CategoriesHolder::kUnsupportedLocaleCode, (locale));

  // The two-letter languages they shadow still resolve.
  TEST_EQUAL(CategoriesHolder::MapLocaleToInteger("fi"), CategoriesHolder::MapLocaleToInteger("fi_FI"), ());
  TEST_NOT_EQUAL(CategoriesHolder::MapLocaleToInteger("fi"), CategoriesHolder::kUnsupportedLocaleCode, ());
  TEST_NOT_EQUAL(CategoriesHolder::MapLocaleToInteger("be_BY"), CategoriesHolder::kUnsupportedLocaleCode, ());
}

UNIT_CLASS_TEST(TestWithClassificator, CategoriesHolder_LoadDefault)
{
  uint32_t counter = 0;
  auto const count = [&counter](CategoriesHolder::Category const &) { ++counter; };

  auto const & categoriesHolder = GetDefaultCategories();
  categoriesHolder.ForEachCategory(count);
  TEST_GREATER(counter, 0, ());

  counter = 0;
  auto const & cuisineCategoriesHolder = GetDefaultCuisineCategories();
  cuisineCategoriesHolder.ForEachCategory(count);
  TEST_GREATER(counter, 0, ());
}

UNIT_CLASS_TEST(TestWithClassificator, CategoriesHolder_SubtypesKeepParentTerms)
{
  auto const & holder = GetDefaultCategories();
  auto const & c = classif();

  // OSM shop=* includes services. The other exclusions have their own distinct search terms.
  auto const shop = c.GetTypeByPath({"shop"});
  set<uint32_t> const independent = {
      c.GetTypeByPath({"amenity", "recycling", "centre"}),      c.GetTypeByPath({"amenity", "shelter", "bomb_shelter"}),
      c.GetTypeByPath({"leisure", "swimming_pool", "private"}), c.GetTypeByPath({"railway", "station", "funicular"}),
      c.GetTypeByPath({"railway", "station", "subway"}),
  };

  map<uint32_t, vector<CategoriesHolder::Category const *>> entries;
  holder.ForEachTypeAndCategory([&](uint32_t type, auto const & category) { entries[type].push_back(&category); });
  for (auto const & [parent, records] : entries)
  {
    if (parent == shop)
      continue;

    c.ForEachInSubtree([&](uint32_t type)
    {
      if (type == parent || !entries.contains(type) || independent.contains(type))
        return;

      // Share a complete parent entry across languages. Other entries can be narrower,
      // e.g. all offices share "office", but only some also match "company".
      set<pair<int8_t, string_view>> terms;
      holder.ForEachNameByType(type, [&](auto const & name) { terms.emplace(name.m_locale, name.m_name); });
      auto const shared = [&](auto const * record)
      {
        return ranges::all_of(record->m_synonyms,
                              [&](auto const & name) { return terms.contains({name.m_locale, name.m_name}); });
      };
      TEST(ranges::any_of(records, shared), (c.GetReadableObjectName(parent), c.GetReadableObjectName(type)));
    }, parent);
  }
}

UNIT_CLASS_TEST(TestWithClassificator, CategoriesHolder_BarberKeepsHairdresserTerms)
{
  auto const & holder = GetDefaultCategories();
  auto const getTypes = [&holder](char const * name)
  {
    vector<uint32_t> types;
    holder.ForEachTypeByName(CategoriesHolder::kEnglishCode, strings::MakeUniString(name),
                             [&types](uint32_t type) { types.push_back(type); });
    return types;
  };

  auto const hairdresser = classif().GetTypeByPath({"shop", "hairdresser"});
  auto const barber = classif().GetTypeByPath({"shop", "hairdresser", "barber"});

  auto const hairdresserTypes = getTypes("hairdresser");
  TEST(base::IsExist(hairdresserTypes, hairdresser), ());
  TEST(base::IsExist(hairdresserTypes, barber), ());

  auto const barberTypes = getTypes("barber");
  TEST(base::IsExist(barberTypes, barber), ());
  TEST(!base::IsExist(barberTypes, hairdresser), ());
}

UNIT_CLASS_TEST(TestWithClassificator, CategoriesHolder_ForEach)
{
  char const kCategories[] =
      "amenity-bar\n"
      "en:abc|ddd-eee\n"
      "\n"
      "amenity-pub\n"
      "en:ddd\n"
      "\n"
      "amenity-cafe\n"
      "en:abc eee\n"
      "\n"
      "amenity-restaurant\n"
      "en:ddd|eee\n"
      "\n"
      "";

  CategoriesHolder holder(make_unique<MemReader>(kCategories, ARRAY_SIZE(kCategories) - 1));

  {
    uint32_t counter = 0;
    holder.ForEachTypeByName(CategoriesHolder::kEnglishCode, strings::MakeUniString("abc"),
                             [&](uint32_t /* type */) { ++counter; });
    TEST_EQUAL(counter, 2, ());
  }

  {
    uint32_t counter = 0;
    holder.ForEachTypeByName(CategoriesHolder::kEnglishCode, strings::MakeUniString("ddd"),
                             [&](uint32_t /* type */) { ++counter; });
    TEST_EQUAL(counter, 3, ());
  }

  {
    uint32_t counter = 0;
    holder.ForEachTypeByName(CategoriesHolder::kEnglishCode, strings::MakeUniString("eee"),
                             [&](uint32_t /* type */) { ++counter; });
    TEST_EQUAL(counter, 3, ());
  }
}

UNIT_CLASS_TEST(TestWithClassificator, CategoriesHolder_RepeatedType)
{
  char const kCategories[] =
      "amenity-bench\n"
      "en:bench\n"
      "de:bank\n"
      "\n"
      "amenity-bench\n"
      "en:seat\n"
      "de:sitz\n";

  CategoriesHolder holder(make_unique<MemReader>(kCategories, sizeof(kCategories) - 1));
  auto const type = classif().GetTypeByPath({"amenity", "bench"});

  vector<string> names;
  holder.ForEachNameByType(type, [&](CategoriesHolder::Category::Name const & name) { names.push_back(name.m_name); });
  sort(names.begin(), names.end());
  TEST_EQUAL(names, (vector<string>{"bank", "bench", "seat", "sitz"}), ());

  holder.ForEachNameByType(classif().GetTypeByPath({"place", "village"}),
                           [&](CategoriesHolder::Category::Name const &) { TEST(false, ("Type has no records")); });

  auto check = [type](CategoriesIndex const & index, string const & query, bool matches)
  {
    vector<uint32_t> result;
    index.GetAssociatedTypes(query, result);
    TEST_EQUAL(result, (matches ? vector<uint32_t>{type} : vector<uint32_t>{}), (query));
  };

  CategoriesIndex index(holder);
  index.AddCategoryByTypeAndLang(type, CategoriesHolder::kEnglishCode);
  for (auto const query : {"bench", "seat"})
    check(index, query, true);
  for (auto const query : {"bank", "sitz"})
    check(index, query, false);

  index.AddCategoryByTypeAndLang(type, CategoriesHolder::MapLocaleToInteger("de"));
  for (auto const query : {"bank", "sitz"})
    check(index, query, true);

  CategoriesIndex allLanguages(holder);
  allLanguages.AddCategoryByTypeAllLangs(type);
  for (auto const query : {"bench", "seat", "bank", "sitz"})
    check(allLanguages, query, true);
}

UNIT_CLASS_TEST(TestWithClassificator, CategoriesIndex_Smoke)
{
  CategoriesHolder holder(make_unique<MemReader>(g_testCategoriesTxt, sizeof(g_testCategoriesTxt) - 1));
  CategoriesIndex index(holder);

  uint32_t type1 = classif().GetTypeByPath({"amenity", "bench"});
  uint32_t type2 = classif().GetTypeByPath({"place", "village"});
  if (type1 > type2)
    swap(type1, type2);
  int8_t lang1 = CategoriesHolder::MapLocaleToInteger("en");
  int8_t lang2 = CategoriesHolder::MapLocaleToInteger("de");

  auto testTypes = [&](string const & query, vector<uint32_t> const & expected)
  {
    vector<uint32_t> result;
    index.GetAssociatedTypes(query, result);
    TEST_EQUAL(result, expected, (query));
  };

  index.AddCategoryByTypeAndLang(type1, lang1);
  testTypes("bench", {type1});
  testTypes("BENCH", {type1});
  testTypes("down", {type1});
  testTypes("benck", {});
  testTypes("strafbank", {});
  index.AddCategoryByTypeAndLang(type1, lang2);
  testTypes("strafbank", {type1});
  testTypes("ie strafbank sc", {type1});
  testTypes("rafb", {type1});
  index.AddCategoryByTypeAndLang(type2, lang1);
  testTypes("i", {type1, type2});

  CategoriesIndex fullIndex(holder);
  fullIndex.AddCategoryByTypeAllLangs(type1);
  fullIndex.AddCategoryByTypeAllLangs(type2);
  vector<CategoriesHolder::Category> cats;

  // The letter 'a' matches "strafbank" and "village".
  // One language is not enough.
  fullIndex.GetCategories("a", cats);

  TEST_EQUAL(cats.size(), 2, ());

  TEST_EQUAL(cats[0].m_synonyms.size(), 8, ());
  TEST_EQUAL(cats[0].m_synonyms[4].m_locale, CategoriesHolder::MapLocaleToInteger("de"), ());
  TEST_EQUAL(cats[0].m_synonyms[4].m_name, "auf die strafbank schicken", ());

  TEST_EQUAL(cats[1].m_synonyms.size(), 3, ());
  TEST_EQUAL(cats[1].m_synonyms[0].m_locale, CategoriesHolder::MapLocaleToInteger("en"), ());
  TEST_EQUAL(cats[1].m_synonyms[0].m_name, "village", ());
}

UNIT_CLASS_TEST(TestWithClassificator, CategoriesIndex_SubstringsInMultiwordName)
{
  // No standalone synonym or category group can mask a failure to match the second word.
  char const kCategories[] =
      "shop-convenience\n"
      "ru:продуктовый магазин\n";

  CategoriesHolder holder(make_unique<MemReader>(kCategories, sizeof(kCategories) - 1));
  CategoriesIndex index(holder);
  auto const type = classif().GetTypeByPath({"shop", "convenience"});
  index.AddCategoryByTypeAndLang(type, CategoriesHolder::MapLocaleToInteger("ru"));

  for (auto const query :
       {"магазин", "МАГАЗИН", "маг", "гази", "зин", "продуктовый магазин", "прод маг", "магазин продуктовый"})
  {
    vector<uint32_t> result;
    index.GetAssociatedTypes(query, result);
    TEST_EQUAL(result, (vector<uint32_t>{type}), (query));
  }

  for (auto const query : {"магазинчик", "магазин одежды"})
  {
    vector<uint32_t> result;
    index.GetAssociatedTypes(query, result);
    TEST(result.empty(), (query, result));
  }
}

UNIT_CLASS_TEST(TestWithClassificator, CategoriesIndex_MultipleTokens)
{
  char const kCategories[] =
      "shop-bakery\n"
      "en:shop of buns\n"
      "\n"
      "shop-butcher\n"
      "en:shop of meat";

  CategoriesHolder holder(make_unique<MemReader>(kCategories, sizeof(kCategories) - 1));
  CategoriesIndex index(holder);

  index.AddAllCategoriesInAllLangs();
  auto testTypes = [&](string const & query, vector<uint32_t> const & expected)
  {
    vector<uint32_t> result;
    index.GetAssociatedTypes(query, result);
    TEST_EQUAL(result, expected, (query));
  };

  uint32_t type1 = classif().GetTypeByPath({"shop", "bakery"});
  uint32_t type2 = classif().GetTypeByPath({"shop", "butcher"});
  if (type1 > type2)
    swap(type1, type2);

  testTypes("shop", {type1, type2});
  testTypes("shop buns", {type1});
  testTypes("shop meat", {type2});
}

UNIT_CLASS_TEST(TestWithClassificator, CategoriesIndex_Groups)
{
  char const kCategories[] =
      "@shop\n"
      "en:shop\n"
      "ru:магазин\n"
      "\n"
      "@meat\n"
      "en:meat\n"
      "\n"
      "shop-bakery|@shop\n"
      "en:buns\n"
      "\n"
      "shop-butcher|@shop|@meat\n"
      "en:butcher\n"
      "";

  CategoriesHolder holder(make_unique<MemReader>(kCategories, sizeof(kCategories) - 1));
  CategoriesIndex index(holder);

  index.AddAllCategoriesInAllLangs();
  auto testTypes = [&](string const & query, vector<uint32_t> const & expected)
  {
    vector<uint32_t> result;
    index.GetAssociatedTypes(query, result);
    TEST_EQUAL(result, expected, (query));
  };

  uint32_t type1 = classif().GetTypeByPath({"shop", "bakery"});
  uint32_t type2 = classif().GetTypeByPath({"shop", "butcher"});
  if (type1 > type2)
    swap(type1, type2);

  testTypes("buns", {type1});
  testTypes("butcher", {type2});
  testTypes("meat", {type2});
  testTypes("shop", {type1, type2});
  testTypes("магазин", {type1, type2});
  testTypes("http", {});
}

#ifdef DEBUG
// A check that this data structure is not too heavy.
UNIT_CLASS_TEST(TestWithClassificator, CategoriesIndex_AllCategories)
{
  CategoriesIndex index;

  index.AddAllCategoriesInAllLangs();
  LOG(LINFO, ("Number of nodes in the CategoriesIndex trie:", index.GetNumTrieNodes()));
  TEST_LESS(index.GetNumTrieNodes(), 300000, ());
}

// A check that this data structure is not too heavy.
UNIT_CLASS_TEST(TestWithClassificator, CategoriesIndex_AllCategoriesEnglishName)
{
  CategoriesIndex index;

  index.AddAllCategoriesInLang(CategoriesHolder::MapLocaleToInteger("en"));
  TEST_LESS(index.GetNumTrieNodes(), 7500, ());
}
#endif
}  // namespace categories_test
