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
  query.Clear();
  query.AppendTokens("5-й переулок");
  query.AppendTokens("1");
  TEST_EQUAL(query.GetCount(), 3, ());
  for (size_t i = 0; i < query.GetCount(); ++i)
    TEST(!query.IsStreetOrdinal(i), ());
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

  query.Clear();
  query.AppendTokens("Die");
  TEST_EQUAL(query.GetCount(), 1, ());
  query.AppendTokens("Die Brücke");
  TEST_EQUAL(query.GetCount(), 2, ());
  query.AppendTokens("The Of");
  TEST_EQUAL(query.GetCount(), 4, ());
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

  // A name keeps a letter only when its other words are street types and directions.
  auto const name = [&settings](std::string const & text)
  {
    Tokenizer tokenizer(settings);
    tokenizer.AppendTokens(text);
    std::vector<std::string> res;
    for (size_t i = 0; i < tokenizer.GetCount(); ++i)
      res.push_back(strings::ToUtf8(tokenizer.GetToken(i)));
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
}

UNIT_TEST(SearchV2_HouseNumberMatchedFactor)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  Tokenizer query(settings);

  // The house number is compared in the normalized form of query tokens.
  TEST(query.Set("main 12a "), ());
  TEST_EQUAL(query.GetHNMatchedFactor("12A", 1), 2, ());
  TEST_EQUAL(query.GetHNMatchedFactor("12", 1), 1, ());
  TEST_EQUAL(query.GetHNMatchedFactor("12A", -1), 1, ());

  TEST(query.Set("main 12"), ());
  TEST_EQUAL(query.GetHNMatchedFactor("12A", 1), 2, ());
  TEST_EQUAL(query.GetHNMatchedFactor("21A", 1), 1, ());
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
  auto const dfa = cache.Get(token, 3);
  TEST_EQUAL(errorsOf(*dfa, "bahnhofstrasse"), 0, ());
  TEST_EQUAL(errorsOf(*dfa, "banhofstrase"), 2, ());
  TEST_EQUAL(errorsOf(*dfa, "landstrasse"), -1, ());

  // The tries of all indexes and the ranking get one automaton of a token.
  TEST_EQUAL(cache.Get(token, 3).get(), dfa.get(), ());
  // Another number of errors is another automaton.
  auto const strict = cache.Get(token, 1);
  TEST_NOT_EQUAL(strict.get(), dfa.get(), ());
  TEST_EQUAL(errorsOf(*strict, "banhofstrase"), -1, ());

  // A held automaton outlives its place in the cache.
  for (int i = 0; i < 100; ++i)
    cache.Get(strings::MakeUniString("token" + std::to_string(i)), 1);
  TEST_NOT_EQUAL(cache.Get(token, 3).get(), dfa.get(), ());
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
    Tokenizer tokens(settings);
    tokens.AppendTokens(name);
    return query.GetMatchedCount(tokens, cache, mask);
  };
  auto constexpr kAll = Tokenizer::kAllTokens;

  // A token of the name matches one query token only.
  TEST_EQUAL(matched("tower tower ", "Tower", kAll), 1, ());
  TEST_EQUAL(matched("tower tower ", "Tower Tower", kAll), 2, ());
  // The prefix matches the start of a token.
  TEST_EQUAL(matched("mai", "Main", kAll), 1, ());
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
}
}  // namespace search_v2_tests
