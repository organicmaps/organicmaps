#include "testing/testing.hpp"

#include "platform/get_text_by_id.hpp"
#include "platform/languages.hpp"
#include "platform/platform.hpp"

#include "base/file_name_utils.hpp"

#include <string>
#include <string_view>
#include <vector>

UNIT_TEST(GetTextByIdEnglishTest)
{
  std::string const shortJson =
      "\
      {\
      \"make_a_slight_right_turn\":\"Make a slight right turn.\",\
      \"in_900_meters\":\"In nine hundred meters.\",\
      \"then\":\"Then.\",\
      \"in_1_mile\":\"In one mile.\"\
      }";

  auto getEnglish = platform::ForTestingGetTextByIdFactory(shortJson, "en");
  TEST_EQUAL((*getEnglish)("make_a_slight_right_turn"), "Make a slight right turn.", ());
  TEST_EQUAL((*getEnglish)("in_900_meters"), "In nine hundred meters.", ());
  TEST_EQUAL((*getEnglish)("then"), "Then.", ());
  TEST_EQUAL((*getEnglish)("in_1_mile"), "In one mile.", ());

  TEST_EQUAL((*getEnglish)("some_nonexistent_key"), "", ());
  TEST_EQUAL((*getEnglish)(""), "", ());
  TEST_EQUAL((*getEnglish)(" "), "", ());
}

UNIT_TEST(GetTextByIdRussianTest)
{
  std::string const shortJson =
      "\
      {\
      \"in_800_meters\":\"Через восемьсот метров.\",\
      \"make_a_slight_right_turn\":\"Держитесь правее.\",\
      \"take_the_6_exit\":\"Сверните на шестой съезд.\",\
      \"in_1_mile\":\"Через одну милю.\"\
      }";

  auto getRussian = platform::ForTestingGetTextByIdFactory(shortJson, "ru");
  TEST_EQUAL((*getRussian)("in_800_meters"), "Через восемьсот метров.", ());
  TEST_EQUAL((*getRussian)("make_a_slight_right_turn"), "Держитесь правее.", ());
  TEST_EQUAL((*getRussian)("take_the_6_exit"), "Сверните на шестой съезд.", ());
  TEST_EQUAL((*getRussian)("in_1_mile"), "Через одну милю.", ());

  TEST_EQUAL((*getRussian)("some_nonexistent_key"), "", ());
  TEST_EQUAL((*getRussian)(""), "", ());
  TEST_EQUAL((*getRussian)(" "), "", ());
}

UNIT_TEST(GetTextByIdKoreanTest)
{
  std::string const shortJson =
      "\
      {\
      \"in_700_meters\":\"700 미터 앞\",\
      \"make_a_right_turn\":\"우회전입니다.\",\
      \"take_the_5_exit\":\"다섯 번째 출구입니다.\",\
      \"in_5000_feet\":\"5000피트 앞\"\
      }";

  auto getKorean = platform::ForTestingGetTextByIdFactory(shortJson, "ko");
  TEST_EQUAL((*getKorean)("in_700_meters"), "700 미터 앞", ());
  TEST_EQUAL((*getKorean)("make_a_right_turn"), "우회전입니다.", ());
  TEST_EQUAL((*getKorean)("take_the_5_exit"), "다섯 번째 출구입니다.", ());
  TEST_EQUAL((*getKorean)("in_5000_feet"), "5000피트 앞", ());

  TEST_EQUAL((*getKorean)("some_nonexistent_key"), "", ());
  TEST_EQUAL((*getKorean)(""), "", ());
  TEST_EQUAL((*getKorean)(" "), "", ());
}

UNIT_TEST(GetTextByIdArabicTest)
{
  std::string const shortJson =
      "\
      {\
      \"in_1_kilometer\":\"بعد كيلو متر واحدٍ\",\
      \"leave_the_roundabout\":\"اخرج من الطريق الدوار\",\
      \"take_the_3_exit\":\"اسلك المخرج الثالث\",\
      \"in_4000_feet\":\"بعد 4000 قدم\"\
      }";

  auto getArabic = platform::ForTestingGetTextByIdFactory(shortJson, "ar");
  TEST_EQUAL((*getArabic)("in_1_kilometer"), "بعد كيلو متر واحدٍ", ());
  TEST_EQUAL((*getArabic)("leave_the_roundabout"), "اخرج من الطريق الدوار", ());
  TEST_EQUAL((*getArabic)("take_the_3_exit"), "اسلك المخرج الثالث", ());
  TEST_EQUAL((*getArabic)("in_4000_feet"), "بعد 4000 قدم", ());

  TEST_EQUAL((*getArabic)("some_nonexistent_key"), "", ());
  TEST_EQUAL((*getArabic)(""), "", ());
  TEST_EQUAL((*getArabic)(" "), "", ());
}

UNIT_TEST(GetTextByIdFrenchTest)
{
  std::string const shortJson =
      "\
      {\
      \"in_1_5_kilometers\":\"Dans un virgule cinq kilomètre.\",\
      \"enter_the_roundabout\":\"Prenez le rond-point.\",\
      \"take_the_2_exit\":\"Prenez la deuxième sortie.\",\
      \"in_3500_feet\":\"Dans trois mille cinq cents pieds.\"\
      }";

  auto getFrench = platform::ForTestingGetTextByIdFactory(shortJson, "fr");
  TEST_EQUAL((*getFrench)("in_1_5_kilometers"), "Dans un virgule cinq kilomètre.", ());
  TEST_EQUAL((*getFrench)("enter_the_roundabout"), "Prenez le rond-point.", ());
  TEST_EQUAL((*getFrench)("take_the_2_exit"), "Prenez la deuxième sortie.", ());
  TEST_EQUAL((*getFrench)("in_3500_feet"), "Dans trois mille cinq cents pieds.", ());

  TEST_EQUAL((*getFrench)("some_nonexistent_key"), "", ());
  TEST_EQUAL((*getFrench)(""), "", ());
  TEST_EQUAL((*getFrench)(" "), "", ());
}

// Every language offered in the TTS picker must ship a sound-strings folder: GetTextByIdFactory
// silently falls back to English when it is missing, so a wrong code yields English voice guidance.
UNIT_TEST(TtsLanguageListHasSoundStrings)
{
  std::string jsonBuffer;
  for (auto const & [code, name] : routing::turns::sound::kLanguageList)
  {
    // Only the non-Android branch of the list is compiled here. Its entries carry no colon, but
    // keep the "bcp47:internal" split anyway: the internal code is what names the folder.
    std::string const locale{code.substr(code.find(':') + 1)};
    TEST(platform::GetJsonBuffer(platform::TextSource::TtsSound, locale, jsonBuffer), (locale, name));
  }
}

// A language without the short name of a map shows the long one in a search address: "Minas Gerais — Norte"
// next to "Minas Gerais" of the other maps of the region.
UNIT_TEST(CountriesStringsHaveShortNames)
{
  std::string_view constexpr kShort = " Short";
  auto const english = platform::GetTextByIdFactory(platform::TextSource::Countries, "en");
  TEST(english, ());
  auto const entries = english->GetAllSortedTranslations();

  Platform::FilesList folders;
  Platform::GetFilesByRegExp(base::JoinPath(GetPlatform().ResourcesDir(), "countries-strings"), "\\.json$", folders);
  TEST_GREATER(folders.size(), 1, ());

  std::vector<std::string> missing;
  std::string jsonBuffer;
  for (auto const & folder : folders)
  {
    auto const locale = base::FilenameWithoutExt(folder);
    TEST(platform::GetJsonBuffer(platform::TextSource::Countries, locale, jsonBuffer), (locale));
    auto const names = platform::ForTestingGetTextByIdFactory(jsonBuffer, locale);
    TEST(names, (locale));
    for (auto const & [id, _] : entries)
      if (id.ends_with(kShort) && !(*names)(id.substr(0, id.size() - kShort.size())).empty() && (*names)(id).empty())
        missing.push_back(locale + ": " + id);
  }
  TEST(missing.empty(), (missing));
}
