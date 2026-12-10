#include "testing/testing.hpp"

#include "search-v2/multilang.hpp"
#include "search-v2/search.hpp"

#include "indexer/feature_meta.hpp"

namespace search_v2_tests
{
using namespace search::v2;

UNIT_TEST(SearchV2_DisplayLanguages)
{
  StringUtf8Multilang names;
  names.AddString("default", "Default");
  names.AddString("es", "Spanish");
  names.AddString("int_name", "International");
  names.AddString("fr", "French");
  names.AddString("ru", "Russian");
  feature::RegionData region;
  region.SetLanguages({"it", "fr"});

  auto const check = [&](std::string const & input, std::string const & device, std::string_view expected)
  { TEST_EQUAL(util::GetBestName(names, region, MakeLangs(input, device)), expected, (input, device)); };

  // Missing explicit names use the MWM languages to choose default vs international.
  check("it", "en", "Default");
  check("fr", "en", "French");
  check("es", "en", "Spanish");
  check("de", "en", "International");
  for (auto const * input : {"it", "fr", "es", "de"})
    check(input, "ru", "Russian");

  // Existing callers can continue supplying one language, or none for default names.
  check("es", "", "Spanish");
  check("", "fr", "French");
  check("", "", "Default");
  check("unknown", "", "Default");
  check("unknown", "ru", "Russian");

  // Native MWM encoding stores a translation equal to default as an empty string.
  names.AddString("ru", "");
  check("es", "ru", "Default");
}

UNIT_TEST(SearchV2_NativeDisplayNameFallbacks)
{
  StringUtf8Multilang names;
  names.AddString("default", "Default");
  names.AddString("int_name", "International, unused suffix");
  names.AddString("en", "English");
  feature::RegionData region;
  region.SetLanguages({"it", "fr"});

  auto const check = [&](std::string const & input, std::string const & device, std::string_view expected)
  { TEST_EQUAL(util::GetBestName(names, region, MakeLangs(input, device)), expected, (input, device)); };

  check("de", "es", "International");
  check("de", "it", "Default");
  check("it", "de", "Default");
  check("it", "en", "English");
  names.RemoveString(StringUtf8Multilang::kInternationalCode);
  check("de", "es", "English");
  names.RemoveString(StringUtf8Multilang::kEnglishCode);
  check("de", "es", "Default");

  // Native region metadata chooses the fallback even when the default name is absent.
  names.RemoveString(StringUtf8Multilang::kDefaultCode);
  names.AddString("es", "Spanish");
  names.AddString("fr", "French");
  check("de", "ru", "French");
}

UNIT_TEST(SearchV2_SimilarDisplayLanguages)
{
  StringUtf8Multilang names;
  names.AddString("default", "Default");
  names.AddString("ru", "Russian");
  names.AddString("es", "Spanish");
  names.AddString("int_name", "International");
  feature::RegionData region;
  region.SetLanguages({"ru"});

  // An explicit input-language name precedes the device's similar-language fallback.
  TEST_EQUAL(util::GetBestName(names, region, MakeLangs("es", "be")), "Spanish", ());
  // Native readable-name rules prefer default over similar languages in their own region.
  TEST_EQUAL(util::GetBestName(names, region, MakeLangs("de", "be")), "Default", ());
  TEST_EQUAL(util::GetBestName(names, region, MakeLangs("be", "de")), "Default", ());

  feature::RegionData foreignRegion;
  foreignRegion.SetLanguages({"fr"});
  TEST_EQUAL(util::GetBestName(names, foreignRegion, MakeLangs("de", "be")), "Russian", ());
  names.RemoveString(StringUtf8Multilang::kDefaultCode);
  TEST_EQUAL(util::GetBestName(names, region, MakeLangs("de", "be")), "Russian", ());
  names.RemoveString(StringUtf8Multilang::GetLangIndex("ru"));
  TEST_EQUAL(util::GetBestName(names, region, MakeLangs("de", "be")), "International", ());
}

UNIT_TEST(SearchV2_LanguageSubtags)
{
  auto constexpr kUnsupported = StringUtf8Multilang::kUnsupportedLanguageCode;
  TEST_EQUAL(util::GetLangCode("de"), StringUtf8Multilang::GetLangIndex("de"), ());
  // OSM script variants fold into the shared language table.
  for (auto const * subtag : {"zh-Hans", "zh-Hant", "ja-Hira", "ja-Latn", "ko-Latn", "zh-Latn-pinyin"})
    TEST_NOT_EQUAL(util::GetLangCode(subtag), kUnsupported, (subtag));
  // A variant without a slot is unknown: it must not select alternative names.
  TEST_EQUAL(util::GetLangCode("sr-Latn"), kUnsupported, ());
  TEST_EQUAL(util::GetLangCode("sr-Latn-RS"), kUnsupported, ());
  TEST(MakeLangs("sr-Latn").empty(), ());
  // The locale of a device has a region: the language is its first subtag, with the script.
  for (auto const * locale : {"en-US", "en_US", "en-150"})
    TEST_EQUAL(util::GetLangCode(locale), StringUtf8Multilang::GetLangIndex("en"), (locale));
  TEST_EQUAL(util::GetLangCode("pt-BR"), StringUtf8Multilang::GetLangIndex("pt"), ());
  TEST_EQUAL(util::GetLangCode("sr-RS"), StringUtf8Multilang::GetLangIndex("sr"), ());
  for (auto const * locale : {"zh-Hans-CN", "zh_Hant_TW", "zh-TW"})
    TEST_EQUAL(util::GetLangCode(locale), StringUtf8Multilang::GetLangIndex("zh"), (locale));
  TEST_EQUAL(util::GetLangCode("xx-YY"), kUnsupported, ());
  TEST_EQUAL(MakeLangs("ru-RU", "en-US").size(), 2, ());
}

UNIT_TEST(SearchV2_DisplayNamesExcludeAliases)
{
  StringUtf8Multilang names;
  names.AddString("alt_name", "Alias");
  names.AddString("old_name", "Old name");
  feature::RegionData region;
  TEST(util::GetBestName(names, region, MakeLangs("en")).empty(), ());
  TEST_EQUAL(util::GetBestName(names, region, MakeLangs("alt_name")), "Alias", ());
  names.AddString("es", "Spanish");
  TEST_EQUAL(util::GetBestName(names, region, MakeLangs("en")), "Spanish", ());
}
}  // namespace search_v2_tests
