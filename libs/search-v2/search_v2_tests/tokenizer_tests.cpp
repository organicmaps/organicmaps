#include "testing/testing.hpp"

#include "search-v2/house_number_parts.hpp"
#include "search-v2/levenshtein_dfa_cache.hpp"
#include "search-v2/tokenizer.hpp"

#include "base/dfa_helpers.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace search_v2_tests
{
UNIT_TEST(SearchV2_CyrillicStreetOrdinals)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);
  auto const check =
      [&](std::string const & text, std::vector<std::string> const & tokens, std::vector<size_t> const & ordinals)
  {
    TEST(query.Set(text), (text));
    TEST_EQUAL(query.GetCount(), tokens.size(), (text));
    for (size_t i = 0; i < tokens.size(); ++i)
    {
      TEST_EQUAL(query.GetTokenUtf8(i), tokens[i], (text, i));
      TEST_EQUAL(query.IsStreetOrdinal(i), std::find(ordinals.begin(), ordinals.end(), i) != ordinals.end(), (text, i));
    }
  };

  // The suffix changes the interpretation, while tokens still match the existing street index.
  check("5-й переулок 1 ", {"5", "переулок", "1"}, {0});
  check("1-й переулок 5 ", {"1", "переулок", "5"}, {0});
  check("5 1-й переулок ", {"5", "1", "переулок"}, {1});
  check("5 й переулок 1 ", {"5", "переулок", "1"}, {0});
  check("и 5-Й переулок 1 ", {"5", "переулок", "1"}, {0});
  check("5-я линия 1 ", {"5", "линия", "1"}, {0});
  check("3-е кольцо 1 ", {"3", "кольцо", "1"}, {0});
  check("1-ы Рабочы завулак 3 ", {"1", "ы", "рабочы", "завулак", "3"}, {0});
  check("Peter’s 5-й переулок 1 ", {"peters", "5", "переулок", "1"}, {1});
  check("5-й 1-й переулок 1 ", {"5", "1", "переулок", "1"}, {0, 1});

  // A conjunction and ordinary house suffixes do not denote ordinals.
  check("5 и переулок 1 ", {"5", "переулок", "1"}, {});
  check("5а переулок 1 ", {"5а", "переулок", "1"}, {});
  check("5 е улица Ленина ", {"5", "улица", "ленина"}, {});
  check("5 я улица Ленина ", {"5", "улица", "ленина"}, {});
  check("8к3 16 корпус 2 ", {"8к3", "16", "корпус", "2"}, {});
  TEST_EQUAL(hn::QueryParse(settings, {strings::MakeUniString("5а")}, false).Match(settings, "5а"), 0, ());
  TEST_EQUAL(hn::QueryParse(settings, {strings::MakeUniString("8к3")}, false).Match(settings, "8к3"), 0, ());
  TEST_EQUAL(hn::QueryParse(
                 settings,
                 {strings::MakeUniString("16"), strings::MakeUniString("корпус"), strings::MakeUniString("2")}, false)
                 .Match(settings, "16 к2"),
             0, ());
}

UNIT_TEST(SearchV2_QueryRoute)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);
  using Names = std::vector<std::string>;
  auto const check =
      [&](std::string const & text, std::string const & key, Names const & names, Tokenizer::TokensMask tokens)
  {
    TEST(query.Set(text), (text));
    auto const & route = query.GetRoute();
    TEST(route, (text));
    TEST_EQUAL(route->m_key, key, (text));
    TEST_EQUAL(route->m_names, names, (text));
    TEST_EQUAL(route->m_tokens, tokens, (text));
  };

  check("State Rd 1 4416 ", "#sr1", {"state rd 1"}, 0b0111);
  check("4416 State Route 12E, Fort Wayne", "#sr12e", {"state route 12e"}, 0b1110);
  check("county route 55 29 ", "#cr55", {"county route 55"}, 0b0111);
  check("Co Rd 55 ", "#cr55", {"co rd 55"}, 0b111);
  // A direction next to the route is of its name too.
  check("US Hwy 22 W ", "#us22", {"us hwy 22", "us hwy 22 w"}, 0b0111);
  check("14277 West State Rd 14 ", "#sr14", {"state rd 14", "west state rd 14"}, 0b11100);
  check("U.S. Route 5 10 ", "#us5", {"u s route 5"}, 0b01111);
  // The number in process is the whole one: the roads of "state rd 12" have words of their own for "state rd 1".
  check("state rd 1", "#sr1", {"state rd 1"}, 0b111);
  // A route without the word of its system has the key of its number alone: the houses of "Route 9" are at "US 9" and
  // at "NY 9".
  check("Route 9 1250 ", "#rt9", {"route 9"}, 0b011);
  check("57 Rte 9N, Keene", "#rt9n", {"rte 9n"}, 0b0110);
  check("Hwy 12 ", "#rt12", {"hwy 12"}, 0b11);
  check("Route 32 North 14 ", "#rt32", {"route 32", "route 32 north"}, 0b0011);
  // The word of a system goes first: the other words of the query are before the route.
  check("old state route 5 ", "#sr5", {"state route 5"}, 0b1110);
  check("old route 22 ", "#rt22", {"route 22"}, 0b110);

  // A road names a route with the word of its system only: "road 5" is a street.
  for (auto const * text : {"state street 1 ", "state 1 ", "county road ", "road 5 ", "route ", "us 20 ",
                            "state road fair 1 ", "state road 4a5 ", "sr 1 ", "route nine "})
  {
    TEST(query.Set(text), (text));
    TEST(!query.GetRoute(), (text));
  }
}

UNIT_TEST(SearchV2_QueryAbbreviationsSurviveStopwords)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);
  for (auto const abbreviation : {"м", "st"})
  {
    auto const text = std::string("the ") + abbreviation + " peter ";
    TEST(query.Set(text), (text));
    TEST_EQUAL(query.GetCount(), 2, (text));
    TEST_EQUAL(query.GetTokenUtf8(0), abbreviation, (text));
    TEST(!query.IsPrefix(0), (text));
  }
  TEST(query.Set("peter st"), ());
  TEST_EQUAL(query.GetTokenUtf8(1), "st", ());
  TEST(query.IsPrefix(1), ());
  TEST(query.Set("the of s peter "), ());
  TEST_EQUAL(query.GetCount(), 1, ());
  TEST_EQUAL(query.GetTokenUtf8(0), "peter", ());

  SettingsHolder const custom(R"({
    "en": {"query_synonyms": {"a": ["saint"]}, "stopwords": ["a", "the"]}
  })");
  Tokenizer customQuery{SettingsHandle(custom)};
  TEST(customQuery.Set("the a peter "), ());
  TEST_EQUAL(customQuery.GetCount(), 2, ());
  TEST_EQUAL(customQuery.GetTokenUtf8(0), "a", ());
  TEST_EQUAL(customQuery.GetTokenUtf8(1), "peter", ());
}

UNIT_TEST(SearchV2_OrdinalQueryReuse)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);
  TEST(query.Set("5-й переулок 1 "), ());
  TEST(query.IsStreetOrdinal(0), ());
  TEST(query.Set("5 переулок 1 "), ());
  TEST(!query.IsStreetOrdinal(0), ());
  TEST(query.Set("5-й переулок 1"), ());
  TEST(query.IsStreetOrdinal(0), ());
  TEST(query.IsHNPrefix(2), ());
  TEST(!query.IsStreetOrdinal(2), ());

  // Removing stopwords and lifting/restoring the prefix must keep metadata aligned.
  TEST(query.Set("и 5-й"), ());
  TEST_EQUAL(query.GetCount(), 2, ());
  TEST(query.IsStreetOrdinal(0), ());
  TEST(query.IsPrefix(1), ());
  TEST(!query.IsStreetOrdinal(1), ());
  TEST(!query.Set(""), ());
  TEST_EQUAL(query.GetCount(), 0, ());
  TEST(query.Set("5а"), ());
  TEST(!query.IsStreetOrdinal(0), ());

  std::string longQuery;
  for (size_t i = 0; i < 40; ++i)
    longQuery += "5-й ";
  TEST(query.Set(longQuery), ());
  TEST_EQUAL(query.GetCount(), Tokenizer::kMaxTokens, ());
  for (size_t i = 0; i < query.GetCount(); ++i)
    TEST(query.IsStreetOrdinal(i), (i));

  // Names drop the same stopwords as queries.
  Tokens name(settings, "5-й переулок");
  name.Append(settings, "1");
  TEST_EQUAL(name.GetCount(), 3, ());
}

// A name may be made of stop words, like the town "Die": such a name and such a query keep them.
UNIT_TEST(SearchV2_StopWordsOnly)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);

  TEST(query.Set("die "), ());
  TEST_EQUAL(query.GetCount(), 1, ());
  TEST_EQUAL(query.GetTokenUtf8(0), "die", ());
  TEST(!query.IsPrefix(0), ());
  TEST(query.Set("the of "), ());
  TEST_EQUAL(query.GetCount(), 2, ());
  // The stop words before another token or a prefix are dropped as before.
  TEST(query.Set("die brücke "), ());
  TEST_EQUAL(query.GetCount(), 1, ());
  TEST(query.Set("die b"), ());
  TEST_EQUAL(query.GetCount(), 1, ());
  TEST(query.IsPrefix(0), ());

  Tokens name(settings, "Die");
  TEST_EQUAL(name.GetCount(), 1, ());
  name.Append(settings, "Die Brücke");
  TEST_EQUAL(name.GetCount(), 2, ());
  name.Append(settings, "The Of");
  TEST_EQUAL(name.GetCount(), 4, ());
}

// A letter which is a stop word names a street next to a street type or a direction: it stays as an optional token,
// and a street named by it keeps it. The other stop words go as before.
UNIT_TEST(SearchV2_StreetLetters)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);
  auto const tokens = [&query](std::string const & text)
  {
    TEST(query.Set(text), (text));
    std::vector<std::string> res;
    for (size_t i = 0; i < query.GetCount(); ++i)
      res.push_back(query.GetTokenUtf8(i) + (query.IsOptional(i) ? "?" : ""));
    return res;
  };
  using Tokens = std::vector<std::string>;
  TEST_EQUAL(tokens("avenue d 5 "), (Tokens{"avenue", "d?", "5"}), ());
  TEST_EQUAL(tokens("5 m street "), (Tokens{"5", "m?", "street"}), ());
  TEST_EQUAL(tokens("i st nw 12 "), (Tokens{"i?", "st", "nw", "12"}), ());
  TEST_EQUAL(tokens("a street"), (Tokens{"a?", "street"}), ());
  TEST_EQUAL(tokens("rue a 12 "), (Tokens{"rue", "a?", "12"}), ());
  TEST_EQUAL(tokens("calle d 3 "), (Tokens{"calle", "d?", "3"}), ());
  TEST_EQUAL(tokens("rua a 7 "), (Tokens{"rua", "a?", "7"}), ());
  // The prefix too, a letter or a street type.
  TEST_EQUAL(tokens("avenue d"), (Tokens{"avenue", "d?"}), ());
  TEST(query.IsPrefix(1), ());
  // A stop word of more letters, or a letter which no street word is next to, is dropped.
  TEST_EQUAL(tokens("rue de la paix "), (Tokens{"rue", "la", "paix"}), ());
  TEST_EQUAL(tokens("bank of america "), (Tokens{"bank", "america"}), ());
  TEST_EQUAL(tokens("main a 5 "), (Tokens{"main", "5"}), ());
  // A query of stop words only keeps them as names.
  TEST_EQUAL(tokens("d "), (Tokens{"d"}), ());
  // A stop word which is a direction alias stays where an address has its direction, at the start of a query or
  // after a number: "s" of "south", not the one after a word.
  TEST_EQUAL(tokens("s fairfax st "), (Tokens{"s?", "fairfax", "st"}), ());
  TEST_EQUAL(tokens("100 s fairfax st "), (Tokens{"100", "s?", "fairfax", "st"}), ());
  TEST_EQUAL(tokens("joe s pizza "), (Tokens{"joe", "pizza"}), ());
  TEST_EQUAL(tokens("women s clothes "), (Tokens{"women", "clothes"}), ());
  // An abbreviation joined by "&" is one token, no stop word and no direction: "s&t" of "S&T Deli".
  TEST_EQUAL(tokens("s&t deli "), (Tokens{"s&t", "deli"}), ());
  TEST_EQUAL(tokens("s&t"), (Tokens{"s&t"}), ());
  TEST(query.IsPrefix(0), ());
  TEST_EQUAL(tokens("s & t deli "), (Tokens{"s?", "t", "deli"}), ());

  // A name keeps a letter only when its other words are street types and directions.
  auto const name = [&settings](std::string const & text)
  {
    search::v2::Tokens const tokens(settings, text);
    std::vector<std::string> res;
    for (size_t i = 0; i < tokens.GetCount(); ++i)
      res.push_back(strings::ToUtf8(tokens.GetToken(i)));
    return res;
  };
  TEST_EQUAL(name("Avenue D"), (Tokens{"avenue", "d"}), ());
  TEST_EQUAL(name("M Street NW"), (Tokens{"m", "street", "nw"}), ());
  TEST_EQUAL(name("Rue A"), (Tokens{"rue", "a"}), ());
  TEST_EQUAL(name("Calle D"), (Tokens{"calle", "d"}), ());
  TEST_EQUAL(name("Rua A"), (Tokens{"rua", "a"}), ());
  TEST_EQUAL(name("Place d'Italie"), (Tokens{"place", "italie"}), ());
  TEST_EQUAL(name("The Crown"), (Tokens{"crown"}), ());
}

UNIT_TEST(SearchV2_QueryTokensLimit)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);

  // Stopwords do not count, and the limit keeps the trailing prefix.
  TEST(query.Set("the t1 of t2 t3 t4 t5 t6 t7 t8 t9 t1"), ());
  TEST_EQUAL(query.GetCount(), Tokenizer::kMaxTokens, ());
  TEST_EQUAL(query.GetTokenUtf8(9), "t1", ());
  TEST(query.IsPrefix(9), ());

  // The cut drops the trailing prefix and house-number separator: the last kept token is complete.
  for (auto const * text : {"t1 t2 t3 t4 t5 t6 t7 t8 t9 10 11", "t1 t2 t3 t4 t5 t6 t7 t8 t9 10 11-"})
  {
    TEST(query.Set(text), (text));
    TEST_EQUAL(query.GetCount(), Tokenizer::kMaxTokens, (text));
    TEST_EQUAL(query.GetTokenUtf8(9), "10", (text));
    TEST(!query.IsPrefix(9), (text));
    TEST(!query.IsHNPrefix(9), (text));
  }

  // The words after the limit are kept apart, without the stop words: a result takes the ones of its address.
  TEST(query.Set("t1 t2 t3 t4 t5 t6 t7 t8 t9 10 11 the t12"), ());
  TEST_EQUAL(query.GetCutTokens().size(), 2, ());
  TEST_EQUAL(strings::ToUtf8(query.GetCutTokens()[0]), "11", ());
  TEST_EQUAL(strings::ToUtf8(query.GetCutTokens()[1]), "t12", ());
  TEST_EQUAL(query.GetCutTokensSize(), 5, ());
  // The last one of a query in process is a start of a word.
  TEST(!query.IsCutPrefix(0), ());
  TEST(query.IsCutPrefix(1), ());
  TEST(query.Set("t1 t2 t3 t4 t5 t6 t7 t8 t9 10 11 "), ());
  TEST_EQUAL(query.GetCutTokens().size(), 1, ());
  TEST(!query.IsCutPrefix(0), ());
  TEST(query.Set("t1 t2 "), ());
  TEST(query.GetCutTokens().empty(), ());
}

UNIT_TEST(SearchV2_TokensOf)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);
  auto const count =
      [&](std::string const & text, std::string const & name, Tokenizer::TokensMask mask = Tokenizer::kAllTokens)
  {
    TEST(query.Set(text), (text));
    return query.GetTokensOf(Tokens(settings, name), mask);
  };

  TEST_EQUAL(count("ice cream shop ", "Ice Cream"), 2, ());
  TEST_EQUAL(count("cream ice ", "Ice Cream"), 2, ());
  TEST_EQUAL(count("ice ", "Ice Cream"), 1, ());
  // The tokens of the mask only.
  TEST_EQUAL(count("ice cream shop ", "Ice Cream", 5), 1, ());
  // No typos.
  TEST_EQUAL(count("ice crem ", "Ice Cream"), 1, ());
  // The last token of a query in process is a prefix.
  TEST_EQUAL(count("ice cre", "Ice Cream"), 2, ());
  TEST_EQUAL(count("ice cre ", "Ice Cream"), 1, ());
}

UNIT_TEST(SearchV2_NamingTokens)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);
  LevenshteinDFACache cache;
  auto const naming =
      [&](std::string const & text, std::string const & name, Tokenizer::TokensMask mask = Tokenizer::kAllTokens)
  {
    TEST(query.Set(text), (text));
    return query.GetNamingTokens(Tokens(settings, name), cache, mask);
  };

  TEST_EQUAL(naming("istanbul airport ", "Istanbul"), 0b01, ());
  // A typo of a word names it, like the search finds it.
  TEST_EQUAL(naming("instanbul airport ", "Istanbul"), 0b01, ());
  // Every word of the name.
  TEST_EQUAL(naming("new airport ", "New York"), 0, ());
  TEST_EQUAL(naming("airport new york ", "New York"), 0b110, ());
  // The tokens of the mask only.
  TEST_EQUAL(naming("new york ", "New York", 0b01), 0, ());
  // The last token of a query in process is a start of a word.
  TEST_EQUAL(naming("airport istanb", "Istanbul"), 0b10, ());
  TEST_EQUAL(naming("airport istanb ", "Istanbul"), 0, ());
  // Every word of the name has a token of its own.
  TEST_EQUAL(naming("hotel baden ", "Baden-Baden"), 0, ());
  TEST_EQUAL(naming("hotel baden baden ", "Baden-Baden"), 0b110, ());
  TEST_EQUAL(naming("hotel baden ba", "Baden-Baden"), 0b110, ());
}

UNIT_TEST(SearchV2_IsHouseNumber)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);

  // The house number is compared in the normalized form of query tokens.
  TEST(query.Set("main 12a "), ());
  TEST(query.IsHouseNumber("12A", 0b10), ());
  TEST(!query.IsHouseNumber("12", 0b10), ());
  TEST(!query.IsHouseNumber("12A", 0), ());

  // A number in process is the house of the number, not a longer one which it starts.
  TEST(query.Set("main 12"), ());
  TEST(query.IsHouseNumber("12", 0b10), ());
  TEST(!query.IsHouseNumber("12A", 0b10), ());
  TEST(!query.IsHouseNumber("21A", 0b10), ());

  // A number of several tokens is the house of all of them: "21.1" is not the house "21", nor "21" the house "21.1".
  TEST(query.Set("rebbergstrasse 21.1 "), ());
  TEST_EQUAL(query.GetCount(), 3, ());
  TEST(query.IsHouseNumber("21.1", 0b110), ());
  TEST(!query.IsHouseNumber("21", 0b110), ());
  TEST(!query.IsHouseNumber("21.1", 0b10), ());
  TEST(!query.IsHouseNumber("21.12", 0b110), ());

  // A part of a building with the number or apart from it: where a digit meets a letter.
  TEST(query.Set("серебрянка 48 к2 "), ());
  TEST_EQUAL(query.GetCount(), 3, ());
  TEST(query.IsHouseNumber("48к2", 0b110), ());
  TEST(query.IsHouseNumber("48 к2", 0b110), ());
  TEST(!query.IsHouseNumber("48", 0b110), ());
  TEST(!query.IsHouseNumber("48к2", 0b10), ());
  TEST(query.Set("серебрянка 48к2 "), ());
  TEST(query.IsHouseNumber("48 к2", 0b10), ());
  // Two numbers are two numbers.
  TEST(query.Set("main 12 3 "), ());
  TEST(!query.IsHouseNumber("123", 0b110), ());
}

UNIT_TEST(SearchV2_LevenshteinDFACache)
{
  using namespace search::v2;
  auto const errorsOf = [](strings::LevenshteinDFA const & dfa, std::string const & word)
  {
    auto state = dfa.Begin();
    strings::DFAMove(state, strings::MakeUniString(word));
    return state.Accepts() ? static_cast<int>(state.ErrorsMade()) : -1;
  };

  LevenshteinDFACache cache;
  auto const token = strings::MakeUniString("bahnhofstrasse");
  auto const dfa = cache.Get(token, 2);
  TEST_EQUAL(errorsOf(*dfa, "bahnhofstrasse"), 0, ());
  TEST_EQUAL(errorsOf(*dfa, "banhofstrase"), 2, ());
  TEST_EQUAL(errorsOf(*dfa, "landstrasse"), -1, ());

  // The tries of all indexes and the ranking get one automaton of a token.
  TEST_EQUAL(cache.Get(token, 2).get(), dfa.get(), ());
  // Another number of errors is another automaton.
  auto const strict = cache.Get(token, 1);
  TEST_NOT_EQUAL(strict.get(), dfa.get(), ());
  TEST_EQUAL(errorsOf(*strict, "banhofstrase"), -1, ());

  // A held automaton outlives its place in the cache.
  for (int i = 0; i < 100; ++i)
    cache.Get(strings::MakeUniString("token" + std::to_string(i)), 1);
  TEST_NOT_EQUAL(cache.Get(token, 2).get(), dfa.get(), ());
  TEST_EQUAL(errorsOf(*dfa, "banhofstrase"), 2, ());
}

UNIT_TEST(SearchV2_MatchedCountWithMask)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  LevenshteinDFACache cache;
  Tokenizer query(settings);
  auto const matched = [&](std::string const & text, std::string const & name, Tokenizer::TokensMask mask)
  {
    TEST(query.Set(text), (text));
    return query.GetMatchedCount(Tokens(settings, name), cache, mask);
  };
  auto constexpr kAll = Tokenizer::kAllTokens;

  // A token of the name matches one query token only.
  TEST_EQUAL(matched("tower tower ", "Tower", kAll), 1, ());
  TEST_EQUAL(matched("tower tower ", "Tower Tower", kAll), 2, ());
  // The most pairs in any order of the name: "bader" is "Baker" with a typo, so "baker" is "Bakes" with one.
  TEST_EQUAL(matched("baker bader ", "Baker Bakes", kAll), 2, ());
  TEST_EQUAL(matched("baker bader ", "Bakes Baker", kAll), 2, ());
  TEST_EQUAL(matched("baker bader ", "Baker Baker", 0b01), 1, ());
  // The prefix matches the start of a token, including an insertion the truncation to the query length would miss.
  TEST_EQUAL(matched("mai", "Main", kAll), 1, ());
  TEST_EQUAL(matched("mai", "Maintenance", kAll), 1, ());
  TEST_EQUAL(matched("bahnof", "Bahnhof", kAll), 1, ());
  TEST_EQUAL(matched("bahn", "Bahnhofstrasse", kAll), 1, ());
  TEST_EQUAL(matched("mai ", "Main", kAll), 0, ());
  // The typos of the name tries, none in a number.
  TEST_EQUAL(matched("bahnhofstrase ", "Bahnhofstrasse", kAll), 1, ());
  TEST_EQUAL(matched("127002 ", "127001", kAll), 0, ());
  // The tokens out of the mask are not matched, in any order of the name.
  TEST_EQUAL(matched("tower london ", "London Tower", kAll), 2, ());
  TEST_EQUAL(matched("tower london ", "London Tower", 0b01), 1, ());
  TEST_EQUAL(matched("tower london ", "London", 0b01), 0, ());
  TEST_EQUAL(matched("tower london ", "London Tower", 0b10), 1, ());
  TEST_EQUAL(matched("tower london ", "London Tower", 0), 0, ());
  // A street type matches its synonyms in any word, like in the street lookup: "str" is "Straße", "ave" "Avenue".
  TEST_EQUAL(matched("neusser str 33 ", "Neusser Straße 33", kAll), 3, ());
  TEST_EQUAL(matched("clifton ave staten ", "Clifton Avenue", kAll), 2, ());
  TEST_EQUAL(matched("str ", "Strand", kAll), 0, ());
}

UNIT_TEST(SearchV2_FullNameOfQueryInProcess)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  LevenshteinDFACache cache;
  Tokenizer query(settings);
  auto const inOrder = [&](std::string const & text, std::string const & name)
  {
    TEST(query.Set(text), (text));
    return query.MatchesInOrder(Tokens(settings, name), cache, Tokenizer::kAllTokens);
  };

  // The last word in process names a whole word only, with its typos: "reston va" is no name of "Reston Valet".
  TEST(inOrder("reston valet", "Reston Valet"), ());
  TEST(!inOrder("reston va", "Reston Valet"), ());
  TEST(inOrder("tisza", "Tisza"), ());
  TEST(!inOrder("tisza", "Tiszaalpár"), ());
  TEST(inOrder("bahnhofstrase", "Bahnhofstrasse"), ());
  // A street type in process is its abbreviation.
  TEST(inOrder("main st", "Main Street"), ());
}

// The whole query in a longer name: a run of its words, at its start or inside it.
// An abbreviation of the query matches the words which it stands for in the names, like the lookup of the names.
UNIT_TEST(SearchV2_QueryAbbreviationsOfNames)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  LevenshteinDFACache cache;
  Tokenizer query(settings);
  TEST(query.Set("ntra sra de asuncion "), ());

  TEST_EQUAL(
      query.GetMatchedCount(Tokens(settings, "Barrio Nuestra Señora de la Asunción"), cache, Tokenizer::kAllTokens),
      query.GetCount(), ());
  TEST(query.MatchesInOrder(Tokens(settings, "Nuestra Señora de Asunción"), cache, Tokenizer::kAllTokens), ());
  // Another word is no word of the abbreviation.
  TEST_EQUAL(query.GetMatchedCount(Tokens(settings, "Nuestro Señor"), cache, Tokenizer::kAllTokens), 0, ());

  // A direction alias of the query is the words of its direction in a name, like in the lookup of the streets: "s"
  // names South Fairfax Street, not North Fairfax Street.
  TEST(query.Set("s fairfax st "), ());
  TEST_EQUAL(query.GetMatchedCount(Tokens(settings, "South Fairfax Street"), cache, Tokenizer::kAllTokens), 3, ());
  TEST_EQUAL(query.GetMatchedCount(Tokens(settings, "North Fairfax Street"), cache, Tokenizer::kAllTokens), 2, ());
  TEST(query.Set("main st nw "), ());
  TEST_EQUAL(query.GetMatchedCount(Tokens(settings, "Main Street North West"), cache, Tokenizer::kAllTokens), 3, ());
}

// A number and its English ordinal are one word of a name both ways: "23 road" is "23rd Road", "129th street" is
// "East 129 Street". So is an English ordinal word: "first street" is "1st Street".
UNIT_TEST(SearchV2_OrdinalsOfNames)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  LevenshteinDFACache cache;
  Tokenizer query(settings);
  auto const inOrder = [&](std::string const & text, std::string const & name)
  {
    TEST(query.Set(text), (text));
    return query.MatchesInOrder(Tokens(settings, name), cache, Tokenizer::kAllTokens);
  };

  TEST(inOrder("23 road ", "23rd Road"), ());
  TEST(inOrder("23rd road ", "23 Road"), ());
  TEST(inOrder("east 129th street ", "East 129 Street"), ());
  TEST(inOrder("1 avenue ", "1st Avenue"), ());
  TEST(!inOrder("23 road ", "22nd Road"), ());
  TEST(!inOrder("23 road ", "230th Road"), ());
  TEST(!inOrder("2 avenue ", "23rd Avenue"), ());
  TEST(inOrder("first street ", "1st Street"), ());
  TEST(inOrder("1st street ", "First Street"), ());
  TEST(inOrder("1 street ", "First Street"), ());
  TEST(inOrder("eleventh st ", "11th Street"), ());
  TEST(!inOrder("first street ", "2nd Street"), ());
  TEST(!inOrder("second street ", "First Street"), ());

  TEST(query.Set("23 road "), ());
  TEST_EQUAL(query.GetNameStart("23rd Road", Tokenizer::kAllTokens), NameStart::Whole, ());
  TEST(query.Set("23rd road "), ());
  TEST_EQUAL(query.GetNameStart("23 Road", Tokenizer::kAllTokens), NameStart::Whole, ());
  TEST(query.Set("23 "), ());
  TEST_EQUAL(query.GetNameStart("23rd Road", Tokenizer::kAllTokens), NameStart::Start, ());
}

// An abbreviation of two parts is its word, normalized like the words of the names.
UNIT_TEST(SearchV2_TwoPartAbbreviations)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);

  TEST(query.Set("Пушкино м-н Серебрянка 48 к2 "), ());
  TEST_EQUAL(query.GetCount(), 5, ());
  TEST_EQUAL(query.GetTokenUtf8(1), "микрораион", ());

  TEST(query.Set("Ленинский пр-т 5 "), ());
  TEST_EQUAL(query.GetCount(), 3, ());
  TEST_EQUAL(query.GetTokenUtf8(1), "проспект", ());
}

UNIT_TEST(SearchV2_QueryRunOfName)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  LevenshteinDFACache cache;
  Tokenizer query(settings);
  auto const run = [&](std::string const & text, std::string const & name)
  {
    TEST(query.Set(text), (text));
    return query.MatchesRun(Tokens(settings, name), cache, Tokenizer::kAllTokens);
  };

  TEST(run("bad neustadt ", "Bad Neustadt an der Saale"), ());
  TEST(run("notre dame de paris ", "Cathédrale Notre-Dame de Paris"), ());
  // The words in a row and in their order.
  TEST(!run("bad saale ", "Bad Neustadt an der Saale"), ());
  TEST(!run("neustadt bad ", "Bad Neustadt an der Saale"), ());
  // The last word in process starts a word of the name, a whole one is the word.
  TEST(run("california acad", "California Academy of Sciences"), ());
  TEST(!run("california acad ", "California Academy of Sciences"), ());
  // With a typo, like a name.
  TEST(run("bad neustat ", "Bad Neustadt an der Saale"), ());
}

UNIT_TEST(SearchV2_UnitWords)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);
  auto const tokens = [&](std::string const & text)
  {
    TEST(query.Set(text), (text));
    std::vector<std::string> res;
    for (size_t i = 0; i < query.GetCount(); ++i)
      res.push_back(query.GetTokenUtf8(i));
    return res;
  };
  using Tokens = std::vector<std::string>;

  // The apartment or the suite of an address goes away with its number.
  TEST_EQUAL(tokens("730 Howard St Apt 4"), Tokens({"730", "howard", "st"}), ());
  TEST_EQUAL(tokens("730 Howard St Apt 4 "), Tokens({"730", "howard", "st"}), ());
  TEST_EQUAL(tokens("720 Olive Way, Suite 103, Seattle"), Tokens({"720", "olive", "way", "seattle"}), ());
  TEST_EQUAL(tokens("Neusser Straße 33 Whg 12"), Tokens({"neusser", "strasse", "33"}), ());
  TEST_EQUAL(tokens("Ленина 5 кв. 12"), Tokens({"ленина", "5"}), ());
  TEST_EQUAL(tokens("Ленина 5 квартира 12 "), Tokens({"ленина", "5"}), ());
  TEST_EQUAL(tokens("Зеленоград кв. 12"), Tokens({"зеленоград", "кв", "12"}), ());
  // A unit word without a number, first or with a postcode is a word: the hotel "Suite 16", the town Apt.
  TEST_EQUAL(tokens("Royal Suite Hotel"), Tokens({"royal", "suite", "hotel"}), ());
  TEST_EQUAL(tokens("Suite 16"), Tokens({"suite", "16"}), ());
  TEST_EQUAL(tokens("Rue de la Paix Apt 84400"), Tokens({"rue", "la", "paix", "apt", "84400"}), ());

  // "unit" is an apartment when the house number is apart from it, else the house itself or a part of its number.
  TEST_EQUAL(tokens("200 Broadway Unit 5"), Tokens({"200", "broadway"}), ());
  TEST_EQUAL(tokens("200 Broadway unit 5b, New York"), Tokens({"200", "broadway", "new", "york"}), ());
  TEST_EQUAL(tokens("Unit 5/120 Collins St"), Tokens({"120", "collins", "st"}), ());
  TEST_EQUAL(tokens("Apt 5, 120 Collins St"), Tokens({"120", "collins", "st"}), ());
  TEST_EQUAL(tokens("Unit 1 Leigh Place"), Tokens({"unit", "1", "leigh", "place"}), ());
  TEST_EQUAL(tokens("Leigh Place Unit 1"), Tokens({"leigh", "place", "unit", "1"}), ());
  TEST_EQUAL(tokens("Leigh Place 1 Unit 3 "), Tokens({"leigh", "place", "1", "unit", "3"}), ());
  TEST_EQUAL(tokens("200 Broadway, NY 10038 Unit 5 "), Tokens({"200", "broadway", "ny", "10038"}), ());
  TEST_EQUAL(tokens("2nd Street Unit 1 "), Tokens({"2nd", "street", "unit", "1"}), ());
  // The letter of an apartment is told by the house number too.
  TEST_EQUAL(tokens("200 Broadway Apt B"), Tokens({"200", "broadway"}), ());
  TEST_EQUAL(tokens("Royal Suite B "), Tokens({"royal", "suite", "b"}), ());
}

UNIT_TEST(SearchV2_HouseLetter)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);
  auto const letters = [&query](std::string const & text)
  {
    TEST(query.Set(text), (text));
    std::string res;
    for (size_t i = 0; i < query.GetCount(); ++i)
      if (query.IsHouseLetter(i))
        res += query.GetTokenUtf8(i);
    return res;
  };
  TEST_EQUAL(letters("Ленина 10 а "), "а", ());
  TEST_EQUAL(letters("Ленина 10 б "), "б", ());
  TEST_EQUAL(letters("Ленина 16 к 2 "), "к", ());
  TEST_EQUAL(letters("Ленина 16 к 2"), "к", ());
  // A preposition, a letter in process, a letter of no number and the one of a street.
  TEST_EQUAL(letters("Ленина 10 в Москве "), "", ());
  TEST_EQUAL(query.GetCount(), 3, ());
  TEST_EQUAL(letters("Ленина 10 а"), "", ());
  TEST_EQUAL(letters("Ленина а "), "", ());
  TEST_EQUAL(letters("100 s fairfax st "), "", ());
}

UNIT_TEST(SearchV2_NameStart)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);
  auto const start =
      [&](std::string const & text, std::string const & name, Tokenizer::TokensMask mask = Tokenizer::kAllTokens)
  {
    TEST(query.Set(text), (text));
    return query.GetNameStart(name, mask);
  };

  TEST_EQUAL(start("gässle ", "Gässle"), NameStart::Whole, ());
  // The tokens name "Im Gässle" in full without its stop word, which is not the query word for word.
  TEST_EQUAL(start("gässle ", "Im Gässle"), NameStart::No, ());
  TEST_EQUAL(start("im gässle ", "Im Gässle"), NameStart::Whole, ());
  TEST_EQUAL(start("im gässle ", "Gässle"), NameStart::No, ());
  // The words go in the order of the name, and they may be its start only.
  TEST_EQUAL(start("tower london ", "Tower London"), NameStart::Whole, ());
  TEST_EQUAL(start("tower london ", "London Tower"), NameStart::No, ());
  TEST_EQUAL(start("tower ", "Tower London"), NameStart::Start, ());
  TEST_EQUAL(start("heide park", "Heide Park Resort"), NameStart::Start, ());
  TEST_EQUAL(start("heide pa", "Heide Park Resort"), NameStart::Start, ());
  TEST_EQUAL(start("heide park resort ", "Heide Park"), NameStart::No, ());
  // The last word of a query in process is a prefix: a longer word of the name which it starts makes the start of the
  // name, not the whole one. "tisza" is the river "Tisza" and begins the village "Tiszaalpár".
  TEST_EQUAL(start("main stre", "Main Street"), NameStart::Start, ());
  TEST_EQUAL(start("main street", "Main Street"), NameStart::Whole, ());
  TEST_EQUAL(start("main stree ", "Main Street"), NameStart::No, ());
  TEST_EQUAL(start("tisza", "Tisza"), NameStart::Whole, ());
  TEST_EQUAL(start("tisza", "Tiszaalpár"), NameStart::Start, ());
  TEST_EQUAL(start("main ", ""), NameStart::No, ());

  // The words of the name tokens of a reading only: with the stop words before and between them, not after them.
  TEST_EQUAL(start("cafe лермонтов ", "Лермонтов", 0b10), NameStart::Whole, ());
  TEST_EQUAL(start("cafe лермонтов ", "Лермонтов"), NameStart::No, ());
  TEST_EQUAL(start("cafe im gässle ", "Im Gässle", 0b10), NameStart::Whole, ());
  TEST_EQUAL(start("hotel in paris ", "Hotel", 0b01), NameStart::Whole, ());
  TEST_EQUAL(start("hotel in paris ", "Hotel in Paris"), NameStart::Whole, ());
  // A street type and its abbreviation are one word.
  TEST_EQUAL(start("santa fe st ", "Santa Fe Street"), NameStart::Whole, ());
  TEST_EQUAL(start("santa fe st", "Santa Fe Street"), NameStart::Whole, ());
  TEST_EQUAL(start("main street ", "Main St"), NameStart::Whole, ());
  TEST_EQUAL(start("main str ", "Main Street"), NameStart::Whole, ());
  TEST_EQUAL(start("main st ", "Main Avenue"), NameStart::No, ());
  // An abbreviation is the word which it stands for.
  TEST_EQUAL(start("st. wendel", "Sankt Wendel"), NameStart::Whole, ());
  TEST_EQUAL(start("st. wendel ", "Sankt Wendeler Straße"), NameStart::No, ());
  TEST_EQUAL(start("sankt moritz ", "St. Moritz Bad"), NameStart::Start, ());
  TEST_EQUAL(start("ntra sra ", "Nuestra Señora de la Asunción"), NameStart::Start, ());
  // A token of another role among them.
  TEST_EQUAL(start("main x street ", "Main Street", 0b101), NameStart::No, ());
  TEST_EQUAL(start("main ", "Main", 0), NameStart::No, ());

  // A query which is not set has no words.
  TEST_EQUAL(Tokenizer(settings).GetNameStart("Main Street", Tokenizer::kAllTokens), NameStart::No, ());
}
}  // namespace search_v2_tests
