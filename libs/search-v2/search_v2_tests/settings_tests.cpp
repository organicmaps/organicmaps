#include "testing/testing.hpp"

#include "search-v2/settings.hpp"
#include "search-v2/street_utils.hpp"
#include "search-v2/tokenizer.hpp"

#include "indexer/search_string_utils.hpp"

#include "base/string_utils.hpp"

#include <algorithm>
#include <initializer_list>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace search_v2_settings_test
{
namespace
{
char const kSettings[] = R"({
  "en": {
    "street_synonyms": {"street": ["st"], "avenue": ["av"], "drive": ["dr"]},
    "direction_aliases": {"n": "north", "nw": "north west"},
    "stopwords": ["the", "of"]
  },
  "ru": {
    "street_synonyms": {"улица": ["ул", "st"]},
    "direction_aliases": {"n": "север"},
    "stopwords": ["имени"]
  }
})";
}

UNIT_TEST(SearchV2_Settings_StreetKeys)
{
  search::v2::SettingsHolder const holder(kSettings);
  search::v2::SettingsHandle const settings(holder);
  auto const check = [&](std::string_view name, std::string_view expected)
  { TEST_EQUAL(strings::ToUtf8(settings.GetStreetNameAsKey(name)), expected, (name)); };

  check("Av. Mulholland Dr", "mulholland drive avenue");
  check("Av. Mulholland St", "avenue mulholland street");
  check("Main Av Dr St", "main avenue drive street");
  check("St. John's St", "johns street street");
  check("N Main St", "north main street");
  check("NW Main St", "north west main street");
  check("ул. Чайковского", "чаиковского улица");
  check("Av. Café", "cafe avenue");

  auto const synonyms = settings.GetStreetSynonyms(strings::MakeUniString("st"));
  std::vector<strings::UniString> const expected = {strings::MakeUniString("street"), strings::MakeUniString("улица")};
  TEST_EQUAL(synonyms, expected, ());
  TEST(settings.GetStreetSynonyms(strings::MakeUniString("street")).empty(), ());

  search::v2::SettingsHandle const russian(holder, {"ru"});
  TEST_EQUAL(strings::ToUtf8(russian.GetStreetNameAsKey("N Main St")), "север main улица", ());
  TEST_EQUAL(strings::ToUtf8(russian.GetStreetNameAsKey("Av Main")), "av main", ());

  // A query token gets the words its direction has in the keys above.
  auto const words = [](search::v2::SettingsHandle const & handle, std::string_view token)
  {
    std::vector<std::string> result;
    for (auto const & word : handle.GetDirectionWords(search::NormalizeAndSimplifyString(token)))
      result.push_back(strings::ToUtf8(word));
    return result;
  };
  TEST_EQUAL(words(settings, "NW"), (std::vector<std::string>{"north", "west"}), ());
  TEST_EQUAL(words(settings, "n"), std::vector<std::string>{"north"}, ());
  TEST_EQUAL(words(russian, "n"), std::vector<std::string>{"север"}, ());
  TEST(words(settings, "north").empty(), ());
  TEST(words(russian, "nw").empty(), ());
}

UNIT_TEST(SearchV2_Settings_AmbiguousStreetAbbreviation)
{
  using namespace search::v2;
  auto const & holder = GetBuiltinSettings();
  SettingsHandle const english(holder, {"en"});
  SettingsHandle const german(holder, {"de"});
  SettingsHandle const combined(holder);
  auto const token = strings::MakeUniString("str");
  auto const street = strings::MakeUniString("street");
  auto const strasse = strings::MakeUniString("strasse");
  TEST_EQUAL(english.GetStreetSynonyms(token), std::vector<strings::UniString>{street}, ());
  TEST_EQUAL(german.GetStreetSynonyms(token), std::vector<strings::UniString>{strasse}, ());
  auto const strada = strings::MakeUniString("strada");
  TEST_EQUAL(combined.GetStreetSynonyms(token), (std::vector<strings::UniString>{street, strasse, strada}), ());

  // The query alias must not change German abbreviations into English index keys.
  for (auto const name : {"Bahnhof Str.", "Bahnhof Straße", "Bahnhof Strasse"})
  {
    TEST_EQUAL(strings::ToUtf8(german.GetStreetNameAsKey(name)), "bahnhof strasse", (name));
    TEST_EQUAL(strings::ToUtf8(combined.GetStreetNameAsKey(name)), "bahnhof strasse", (name));
  }
  TEST_EQUAL(strings::ToUtf8(english.GetStreetNameAsKey("Southwest St")), "south west street", ());
  TEST_EQUAL(strings::ToUtf8(combined.GetStreetNameAsKey("Southwest St")), "south west street", ());
  TEST_EQUAL(strings::ToUtf8(english.GetStreetNameAsKey("Bahnhof Str")), "bahnhof str", ());
}

UNIT_TEST(SearchV2_Settings_CompoundQueries)
{
  using namespace search::v2;
  SettingsHandle const german(GetBuiltinSettings(), {"de"});
  using street::GetEqualQueryCandidates;
  TEST_EQUAL(GetEqualQueryCandidates(german, "xyzstrasse"), (std::vector<std::string>{"xyz", "xyzstr"}), ());
  auto const abbreviated = GetEqualQueryCandidates(german, "xyzstr");
  TEST(!abbreviated.empty() && abbreviated.front() == "xyz", (abbreviated));
  TEST(GetEqualQueryCandidates(german, "hamburg").empty(), ());
  TEST(GetEqualQueryCandidates(german, "str").empty(), ());

  using street::GetEqualIndexCandidates;
  // The type is the end of the name, whatever comes before it.
  TEST_EQUAL(GetEqualIndexCandidates(german, "strassenbahnstrasse"),
             (std::vector<std::string>{"strassenbahn", "strassenbahnstr"}), ());
  TEST_EQUAL(GetEqualIndexCandidates(german, "austrasse"), (std::vector<std::string>{"au", "austr"}), ());
  // The base is a word, not a letter: "Rue de la Vallée", "Mallee Road".
  for (auto const name : {"vallee", "mallee", "xstrasse"})
  {
    TEST(GetEqualIndexCandidates(german, name).empty(), (name));
    TEST(GetEqualQueryCandidates(german, name).empty(), (name));
  }
  TEST(GetEqualQueryCandidates(german, "xstr").empty(), ());
  // The type alone has an empty base.
  TEST_EQUAL(GetEqualIndexCandidates(german, "allee"), (std::vector<std::string>{"", "al"}), ());
}

UNIT_TEST(SearchV2_Settings_QuerySynonyms)
{
  using namespace search::v2;
  SettingsHolder const holder(R"({
    "en": {
      "query_synonyms": {"ST": ["Saint", "saint"], "a": ["the", "Saint"]},
      "stopwords": ["the", "a"]
    },
    "ru": {"query_synonyms": {"st": ["святой"]}}
  })");
  SettingsHandle const combined(holder);
  auto const normalize = [](std::string_view text) { return search::NormalizeAndSimplifyString(text); };
  TEST_EQUAL(combined.GetQuerySynonyms(normalize("st")),
             (std::vector<strings::UniString>{normalize("saint"), normalize("святой")}), ());
  TEST_EQUAL(combined.GetQuerySynonyms(normalize("a")), (std::vector<strings::UniString>{normalize("saint")}), ());
  TEST_EQUAL(SettingsHandle(holder, {"ru"}).GetQuerySynonyms(normalize("st")),
             (std::vector<strings::UniString>{normalize("святой")}), ());

  SettingsHandle const builtin(GetBuiltinSettings());
  auto const check = [&](std::string_view token, std::initializer_list<std::string_view> values)
  {
    std::vector<strings::UniString> expected;
    for (auto const value : values)
      expected.push_back(normalize(value));
    std::sort(expected.begin(), expected.end());
    TEST_EQUAL(builtin.GetQuerySynonyms(normalize(token)), expected, (token));
  };
  check("st", {"saint", "sankt", "sint"});
  check("saint", {"sankt", "st"});
  check("sankt", {"st"});
  check("dr", {"doctor", "doutor"});
  check("ntra", {"nuestra"});
  check("sra", {"senora"});
  check("sta", {"santa"});
  check("св", {"святой", "святого", "святая", "святые", "святых", "свято"});
  check("б", {"большая", "большой"});
  check("бол", {"большая", "большой"});
  check("м", {"малая", "малый"});
  check("мал", {"малая", "малый"});
  check("нов", {"новая", "новый"});
  check("стар", {"старая", "старый"});
  for (auto const token : {"sai", "ntr", "doc", "unknown", "s", "sw", "al", "pl", "cd", "пр", "наб", "ш"})
    TEST(builtin.GetQuerySynonyms(normalize(token)).empty(), (token));

  // The English ordinal of a number: "23 road" is "23rd Road", and back "129th street" is "East 129 Street".
  auto const ordinal = [&](std::string_view number) { return strings::ToUtf8(*builtin.GetOrdinal(normalize(number))); };
  TEST_EQUAL(ordinal("1"), "1st", ());
  TEST_EQUAL(ordinal("2"), "2nd", ());
  TEST_EQUAL(ordinal("23"), "23rd", ());
  TEST_EQUAL(ordinal("4"), "4th", ());
  TEST_EQUAL(ordinal("10"), "10th", ());
  TEST_EQUAL(ordinal("11"), "11th", ());
  TEST_EQUAL(ordinal("12"), "12th", ());
  TEST_EQUAL(ordinal("113"), "113th", ());
  TEST_EQUAL(ordinal("101"), "101st", ());
  TEST(!builtin.GetOrdinal(normalize("23a")), ());
  TEST(builtin.GetQuerySynonyms(normalize("23")).empty(), ());
  TEST(builtin.IsOrdinal(normalize("23"), normalize("23rd")), ());
  TEST(!builtin.IsOrdinal(normalize("23"), normalize("23th")), ());
  TEST(!builtin.IsOrdinal(normalize("23rd"), normalize("23")), ());
  TEST(!builtin.IsOrdinal(normalize("2"), normalize("23rd")), ());
  auto const number = [&](std::string_view ordinal)
  {
    auto const res = builtin.GetOrdinalNumber(normalize(ordinal));
    return res ? strings::ToUtf8(*res) : std::string();
  };
  TEST_EQUAL(number("23rd"), "23", ());
  TEST_EQUAL(number("101st"), "101", ());
  TEST_EQUAL(number("112th"), "112", ());
  for (auto const * token : {"23", "23th", "23rds", "rd", "a23rd", "2a3rd", ""})
    TEST_EQUAL(number(token), "", (token));

  SettingsHandle const english(GetBuiltinSettings(), {"en"});
  SettingsHandle const russian(GetBuiltinSettings(), {"ru"});
  SettingsHandle const spanish(GetBuiltinSettings(), {"es"});
  TEST(english.GetQuerySynonyms(normalize("св")).empty(), ());
  TEST(english.GetQuerySynonyms(normalize("ntra")).empty(), ());
  TEST(russian.GetQuerySynonyms(normalize("st")).empty(), ());
  TEST(!russian.GetOrdinal(normalize("23")), ());
  TEST(!russian.GetOrdinalNumber(normalize("23rd")), ());
  TEST_EQUAL(spanish.GetQuerySynonyms(normalize("ntra")), (std::vector<strings::UniString>{normalize("nuestra")}), ());

  // Name-query aliases do not change indexed street keys.
  TEST_EQUAL(strings::ToUtf8(builtin.GetStreetNameAsKey("St Peter Basilica")), "peter basilica street", ());
}

// The words of street names which are one word: the numbers of the ordinal words, the street types of Kazakh and of
// Russian.
UNIT_TEST(SearchV2_Settings_SameStreetWord)
{
  using namespace search::v2;
  auto const normalize = [](std::string_view text) { return search::NormalizeAndSimplifyString(text); };
  SettingsHandle const builtin(GetBuiltinSettings());
  auto const same = [&](std::string_view word, std::string_view other)
  { return builtin.IsSameStreetWord(normalize(word), normalize(other)); };

  auto const number = [&](std::string_view word)
  {
    auto const res = builtin.GetNumber(normalize(word));
    return res ? strings::ToUtf8(*res) : std::string();
  };
  TEST_EQUAL(number("23"), "23", ());
  TEST_EQUAL(number("23rd"), "23", ());
  TEST_EQUAL(number("First"), "1", ());
  TEST_EQUAL(number("eleventh"), "11", ());
  TEST_EQUAL(number("twentieth"), "20", ());
  for (auto const * word : {"23a", "street", "firsts", ""})
    TEST_EQUAL(number(word), "", (word));

  TEST(same("first", "1st"), ());
  TEST(same("1st", "First"), ());
  TEST(same("first", "1"), ());
  TEST(same("23", "23rd"), ());
  TEST(!same("first", "2nd"), ());
  TEST(!same("23", "23th"), ());

  TEST(same("көшесі", "улица"), ());
  TEST(same("даңғылы", "проспект"), ());
  TEST(same("көчөсү", "ул"), ());
  TEST(!same("көшесі", "проспект"), ());
  TEST(builtin.IsStreetType(normalize("көшесі")), ());
}

// A street type in process: the index has the key of the type, which starts with another word.
UNIT_TEST(SearchV2_Settings_StreetTypeInProcess)
{
  using namespace search::v2;
  SettingsHandle const builtin(GetBuiltinSettings());
  auto const keys = [&](std::string_view prefix)
  {
    // Several types of a language may have one key.
    std::set<std::string> res;
    for (auto const & key : builtin.GetStreetSynonyms(search::NormalizeAndSimplifyString(prefix), true /* isPrefix */))
      res.insert(strings::ToUtf8(key));
    return res;
  };
  using Keys = std::set<std::string>;

  for (auto const * prefix : {"кө", "көш", "көше", "көшесі", "көчөс"})
    TEST_EQUAL(keys(prefix), Keys({"улица"}), (prefix));
  TEST_EQUAL(keys("даңғ"), Keys({"проспект"}), ());
  for (auto const * prefix : {"bl", "blv"})
    TEST_EQUAL(keys(prefix), Keys({"boulevard", "bulvari"}), (prefix));
  TEST_EQUAL(keys("blvd"), Keys({"boulevard"}), ());
  TEST_EQUAL(keys("pkw"), Keys({"parkway"}), ());

  // The prefix search finds these keys, a letter starts too many words, and the last one starts no type.
  for (auto const * prefix : {"ave", "ул", "str", "к", "көшесім", ""})
    TEST(keys(prefix).empty(), (prefix, keys(prefix)));
}

// The Portuguese street types and name abbreviations, with the ones which other languages take in the index.
UNIT_TEST(SearchV2_Settings_Portuguese)
{
  using namespace search::v2;
  SettingsHandle const combined(GetBuiltinSettings());
  auto const uni = [](std::string_view s) { return search::NormalizeAndSimplifyString(s); };
  for (auto const * type : {"rua", "avenida", "rodovia", "estrada", "travessa", "alameda", "praça"})
    TEST(combined.IsStreetType(uni(type)), (type));
  TEST_EQUAL(strings::ToUtf8(combined.GetStreetNameAsKey("Praça Tiradentes")), "tiradentes praca", ());
  TEST_EQUAL(strings::ToUtf8(combined.GetStreetNameAsKey("Trav. Augusta")), "augusta travessa", ());
  // An abbreviation of a name too: "Rua Prof. Artur Ramos".
  auto synonyms = combined.GetQuerySynonyms(uni("prof"));
  TEST(std::find(synonyms.begin(), synonyms.end(), uni("professor")) != synonyms.end(), ());
  // "r" stays the French "rue" of the index.
  TEST_EQUAL(strings::ToUtf8(combined.GetStreetNameAsKey("R. de Rivoli")), "de rivoli rue", ());
}

// The articles which tell places apart are no stop words: they are kept, but find nothing alone.
UNIT_TEST(SearchV2_Settings_Articles)
{
  using namespace search::v2;
  SettingsHandle const combined(GetBuiltinSettings());
  auto const uni = [](std::string_view s) { return search::NormalizeAndSimplifyString(s); };
  for (auto const * article : {"la", "le"})
  {
    TEST(combined.IsArticle(uni(article)), (article));
    TEST(!combined.IsStopWord(uni(article)), (article));
  }
  for (auto const * word : {"de", "the", "paix", "las"})
    TEST(!combined.IsArticle(uni(word)), (word));
  TEST(!SettingsHandle(GetBuiltinSettings(), {"en"}).IsArticle(uni("la")), ());
}

UNIT_TEST(SearchV2_Settings_StreetSynonymLanguages)
{
  using namespace search::v2;
  auto const & holder = GetBuiltinSettings();
  auto const check =
      [&](std::string const & language, std::string_view token, std::initializer_list<std::string_view> values)
  {
    SettingsHandle const settings(holder, {language});
    std::vector<strings::UniString> expected;
    for (auto const value : values)
      expected.push_back(search::NormalizeAndSimplifyString(value));
    auto actual = settings.GetStreetSynonyms(search::NormalizeAndSimplifyString(token));
    std::sort(expected.begin(), expected.end());
    std::sort(actual.begin(), actual.end());
    actual.erase(std::unique(actual.begin(), actual.end()), actual.end());
    TEST_EQUAL(actual, expected, (language, token));
  };
  check("en", "st", {"street"});
  check("en", "blvrd", {"boulevard"});
  check("en", "rt", {"route"});
  check("de", "al", {"allee"});
  check("de", "alle", {"allee"});
  check("ru", "кв", {"квартал"});
  check("ru", "наб", {"набережная"});
  check("be", "наб", {"набярэжная"});
  check("uk", "наб", {"набережна"});
  check("ru", "пр", {"проспект", "проезд"});
  check("be", "пр", {"праспект", "праезд"});
  check("uk", "пр", {"проспект", "провулок", "проїзд"});
  check("ru", "ал", {"аллея"});
  check("be", "ал", {"алея"});
  check("uk", "ал", {"алея"});
  check("ru", "пл", {"площадь"});
  check("be", "пл", {"плошча"});
  check("uk", "пл", {"площа"});
  check("ru", "туп", {"тупик"});
  check("be", "туп", {"тупік"});
  check("uk", "туп", {"тупик"});
  check("ru", "ш", {"шоссе"});
  check("be", "ш", {"шаша"});
  check("uk", "ш", {"шосе"});
  check("tr", "cd", {"caddesi"});
  check("tr", "sk", {"sokak"});
  check("tr", "sokağı", {"sokak"});
  check("hu", "krt", {"körút"});
  check("ca", "ctra", {"carretera"});
  check("id", "jln", {"jalan"});
  check("lt", "gatvė", {"gasse"});
  check("lt", "prospektas", {"pr"});
  check("ro", "str", {"strada"});
  check("pl", "ul", {"ulica"});
  check("pt", "trav", {"travessa"});
  check("pt", "pca", {"praça"});
  check("pt", "rod", {"rodovia"});
  // "r" names a French "rue" in the index and is a Portuguese "rua" of a query too.
  check("pt", "r", {"rua"});
  check("fr", "r", {"rue"});
  check("ru", "cd", {});
  check("be", "кв", {});

  // Query-only multilingual aliases preserve native Russian abbreviated index keys.
  SettingsHandle const combined(holder);
  for (auto const & names : {std::pair{"Мира наб", "Мира набережная"}, std::pair{"Ленина ш", "Ленина шоссе"},
                             std::pair{"Героев ал", "Героев аллея"}, std::pair{"Yakut Sk.", "Yakut Sokağı"},
                             std::pair{"Yakut Sokak", "Yakut Sokağı"}, std::pair{"Gardino g.", "Gardino gatvė"},
                             std::pair{"Jl. Braga", "Jalan Braga"}})
    TEST_EQUAL(combined.GetStreetNameAsKey(names.first), combined.GetStreetNameAsKey(names.second), (names));

  auto const isType = [&](std::string_view word)
  { return combined.IsStreetType(search::NormalizeAndSimplifyString(word)); };
  for (auto const * word : {"via", "piazza", "carrer", "utca", "út", "iela", "strada", "đường"})
    TEST(isType(word), (word));
  // "camí" of Catalan is a mosque of Turkish, the rest are for queries only.
  for (auto const * word : {"camí", "cami", "pr", "tak"})
    TEST(!isType(word), (word));

  SettingsHolder const custom(R"({"en": {"street_query_synonyms": {"rd": "road", "pl": ["place", "platz"]}}})");
  SettingsHandle const customSettings(custom);
  TEST_EQUAL(customSettings.GetStreetSynonyms(strings::MakeUniString("rd")),
             (std::vector<strings::UniString>{strings::MakeUniString("road")}), ());
  TEST_EQUAL(customSettings.GetStreetSynonyms(strings::MakeUniString("pl")),
             (std::vector<strings::UniString>{strings::MakeUniString("place"), strings::MakeUniString("platz")}), ());
}

// A place name or an address may have the word of the place type: addr:place "Tolvajos tanya" of the place
// "Tolvajos" (issue #9267).
UNIT_TEST(SearchV2_Settings_PlaceSynonyms)
{
  using search::v2::SettingsHandle;
  using search::v2::SettingsHolder;
  auto const uni = [](std::string_view s) { return search::NormalizeAndSimplifyString(s); };

  SettingsHandle const builtin(search::v2::GetBuiltinSettings());
  TEST(builtin.IsPlaceType(uni("tanya")), ());
  TEST(!builtin.IsPlaceType(uni("tolvajos")), ());
  TEST_EQUAL(builtin.GetPlaceNameWithoutType(uni("Tolvajos tanya")), uni("Tolvajos"), ());
  // The rest of the name keeps its chars.
  TEST_EQUAL(builtin.GetPlaceNameWithoutType(uni("I. körzet tanya")), uni("I. körzet"), ());
  for (auto const name : {"Tolvajos", "tanya", ""})
    TEST(builtin.GetPlaceNameWithoutType(uni(name)).empty(), (name));
  // The cases of OSM: the house and its place of the name without the word.
  for (auto const & [name, place] :
       {std::pair{"микрорайон Новый", "Новый"}, std::pair{"СНТ «Восход-2»", "Восход-2"},
        std::pair{"Lugar de Mazas", "Mazas"}, std::pair{"Santa Rita Subdivision", "Santa Rita"},
        std::pair{"Tovstrup Stationsby", "Tovstrup"}, std::pair{"Kolonia Waniewo", "Waniewo"}})
    TEST_EQUAL(builtin.GetPlaceNameWithoutType(uni(name)), uni(place), (name));

  // A type at the start goes with the stop words after it; an abbreviation is a type too.
  SettingsHolder const custom(R"({"es": {"stopwords": ["de"], "place_synonyms": {"lugar": ["lg"]}}})");
  SettingsHandle const settings(custom);
  TEST_EQUAL(settings.GetPlaceNameWithoutType(uni("Lugar de Arriba")), uni("Arriba"), ());
  TEST_EQUAL(settings.GetPlaceNameWithoutType(uni("Lg Arriba")), uni("Arriba"), ());
  TEST_EQUAL(settings.GetPlaceNameWithoutType(uni("Lugar de")), uni("de"), ());
  TEST(settings.GetPlaceNameWithoutType(uni("Arriba de Lugo")).empty(), ());
}

UNIT_TEST(SearchV2_Settings_Stopwords)
{
  search::v2::SettingsHolder const holder(kSettings);
  search::v2::SettingsHandle const settings(holder);
  for (auto const word : {"the", "of", "имени"})
    TEST(settings.IsStopWord(strings::MakeUniString(word)), (word));
  for (auto const word : {"t", "theatre", "имен", "именина", ""})
    TEST(!settings.IsStopWord(strings::MakeUniString(word)), (word));
  for (auto const word : {"", "t", "th", "the", "им", "имени"})
    TEST(settings.IsStopWordPrefix(strings::MakeUniString(word)), (word));
  for (auto const word : {"theatre", "off", "именя", "z"})
    TEST(!settings.IsStopWordPrefix(strings::MakeUniString(word)), (word));

  search::v2::SettingsHandle const russian(holder, {"ru"});
  TEST(!russian.IsStopWord(strings::MakeUniString("the")), ());
  TEST(!russian.IsStopWordPrefix(strings::MakeUniString("th")), ());
  TEST(russian.IsStopWord(strings::MakeUniString("имени")), ());

  search::v2::Tokenizer tokenizer(settings);
  TEST(tokenizer.Set("the Main of "), ());
  TEST_EQUAL(tokenizer.GetCount(), 1, ());
  TEST_EQUAL(tokenizer.GetTokenUtf8(0), "main", ());
  TEST(!tokenizer.IsPrefix(0), ());
  TEST(tokenizer.Set("the Main th"), ());
  TEST_EQUAL(tokenizer.GetCount(), 2, ());
  TEST_EQUAL(tokenizer.GetTokenUtf8(1), "th", ());
  TEST(tokenizer.IsPrefix(1), ());
  // A query of stop words only keeps them, @see SearchV2_StopWordsOnly.
  TEST(tokenizer.Set("the of "), ());
  TEST_EQUAL(tokenizer.GetCount(), 2, ());
}

// Every map and every query take the stop words of all the languages: an English keyboard types the names of
// French, Spanish, Italian and German places.
UNIT_TEST(SearchV2_Settings_StopWordsOfLanguages)
{
  search::v2::SettingsHandle const settings(search::v2::GetBuiltinSettings());
  search::v2::Tokenizer tokenizer(settings);
  auto const tokens = [&tokenizer](std::string const & query)
  {
    TEST(tokenizer.Set(query), (query));
    std::vector<std::string> result;
    for (size_t i = 0; i < tokenizer.GetCount(); ++i)
      result.push_back(tokenizer.GetTokenUtf8(i));
    return result;
  };
  using Tokens = std::vector<std::string>;
  TEST_EQUAL(tokens("gare de lyon paris "), (Tokens{"gare", "lyon", "paris"}), ());
  TEST_EQUAL(tokens("rue du bac "), (Tokens{"rue", "bac"}), ());
  TEST_EQUAL(tokens("via dei mille "), (Tokens{"via", "mille"}), ());
  TEST_EQUAL(tokens("haus der kunst "), (Tokens{"haus", "kunst"}), ());
  // A word which tells a place from another one of the bare name is no stop word: "Las Palmas" is not "Palmas",
  // "Del Mar" is not "Mar", "IL" is a state of "Springfield IL", and "AI" is a word of "Bo'ai".
  TEST_EQUAL(tokens("calle de la paz "), (Tokens{"calle", "la", "paz"}), ());
  TEST_EQUAL(tokens("las palmas "), (Tokens{"las", "palmas"}), ());
  TEST_EQUAL(tokens("los altos "), (Tokens{"los", "altos"}), ());
  TEST_EQUAL(tokens("le havre "), (Tokens{"le", "havre"}), ());
  TEST_EQUAL(tokens("del mar "), (Tokens{"del", "mar"}), ());
  TEST_EQUAL(tokens("springfield il "), (Tokens{"springfield", "il"}), ());
  TEST_EQUAL(tokens("bo'ai "), (Tokens{"bo", "ai"}), ());
  // "al" of the Latin names of the Arabic places is a workaround, @see kBuiltInConfig.
  TEST_EQUAL(tokens("Al-Andalus El-Jadida "), (Tokens{"andalus", "el", "jadida"}), ());
  // A name of stop words only keeps them.
  TEST_EQUAL(tokens("de du "), (Tokens{"de", "du"}), ());
}
}  // namespace search_v2_settings_test
