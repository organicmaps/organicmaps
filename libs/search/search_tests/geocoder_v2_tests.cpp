#include "testing/testing.hpp"

#include "search/geocoder_v2.hpp"
#include "search/query_params.hpp"
#include "search/token_range.hpp"

#include "search-v2/settings.hpp"
#include "search-v2/tokenizer.hpp"

#include "indexer/search_delimiters.hpp"
#include "indexer/search_string_utils.hpp"

#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"

#include <optional>
#include <string>
#include <vector>

namespace geocoder_v2_tests
{
using namespace search;
using P = v2::PredicateT;

// The tokens of the processor for a query which ends with a delimiter, @see Processor::SetQuery.
QueryParams MakeParams(std::string const & query)
{
  std::vector<strings::UniString> tokens;
  SplitUniString(NormalizeAndSimplifyString(query), base::MakeBackInsertFunctor(tokens), Delimiters());
  QueryParams params;
  params.Init(query, tokens, false /* isLastPrefix */);
  return params;
}

UNIT_TEST(GeocoderV2_TokensOverDroppedStopWords)
{
  v2::SettingsHandle const settings(v2::GetBuiltinSettings());
  v2::Tokenizer tokenizer(settings);
  std::string const query = "Большой проспект В. О. 5 ";
  TEST(tokenizer.Set(query), ());
  auto const params = MakeParams(query);
  TEST_EQUAL(params.GetNumTokens(), 5, ());

  // The v2 tokenizer drops the stop words "в" and "о", the processor keeps them.
  TokensMap const tokens(tokenizer, params);
  TEST_EQUAL(tokens.m_processor, (std::vector<TokenRange>{{0, 1}, {1, 2}, {4, 5}}), ());
  TEST_EQUAL(tokens.m_dropped, (std::vector<bool>{false, false, true, true, false}), ());

  // The street takes the stop words after it, the house number has none.
  v2::SearchResult::Parse const parse = {P::STREET, P::STREET, P::HOUSE};
  TEST_EQUAL(GetRange(parse, tokens, {P::STREET}), TokenRange(0, 4), ());
  TEST_EQUAL(GetRange(parse, tokens, {P::HOUSE}), TokenRange(4, 5), ());
  TEST_EQUAL(GetRange(parse, tokens, {P::POI, P::HOUSE}), TokenRange(4, 5), ());
  TEST(GetRange(parse, tokens, {P::PLACE}).Empty(), ());
  // A left out token is not in the range.
  TEST_EQUAL(GetRange({P::STREET, P::COUNT, P::HOUSE}, tokens, {P::STREET}), TokenRange(0, 1), ());
}

// An abbreviation joined by "&" is one token of search v2 and several ones of the processor, none of them dropped.
UNIT_TEST(GeocoderV2_TokensOfAbbreviation)
{
  v2::SettingsHandle const settings(v2::GetBuiltinSettings());
  v2::Tokenizer tokenizer(settings);
  std::string const query = "boston s&t deli ";
  TEST(tokenizer.Set(query), ());
  TEST_EQUAL(tokenizer.GetCount(), 3, ());
  auto const params = MakeParams(query);
  TEST_EQUAL(params.GetNumTokens(), 4, ());

  TokensMap const tokens(tokenizer, params);
  TEST_EQUAL(tokens.m_dropped, std::vector<bool>(4, false), ());
  TEST_EQUAL(GetRange({P::PLACE, P::POI, P::POI}, tokens, {P::PLACE}), TokenRange(0, 1), ());
  TEST_EQUAL(GetRange({P::PLACE, P::POI, P::POI}, tokens, {P::POI}), TokenRange(1, 4), ());
  TEST_EQUAL(GetRange({P::PLACE, P::POI, P::COUNT}, tokens, {P::POI}), TokenRange(1, 3), ());
}

// The words of a long query after the last token of search v2 are not its stop words: the place of the last token
// does not take them, and the v1 geocoder does not get them for a part of its locality.
UNIT_TEST(GeocoderV2_TokensBeforeCutWords)
{
  v2::SettingsHandle const settings(v2::GetBuiltinSettings());
  v2::Tokenizer tokenizer(settings);
  std::string const query = "alpha bravo charlie delta echo foxtrot golf kilo india boston unknown tail ";
  TEST(tokenizer.Set(query), ());
  TEST_EQUAL(tokenizer.GetCount(), v2::Tokenizer::kMaxTokens, ());
  TEST_EQUAL(tokenizer.GetCutTokens().size(), 2, ());
  auto const params = MakeParams(query);
  TEST_EQUAL(params.GetNumTokens(), 12, ());

  TokensMap const tokens(tokenizer, params);
  TEST_EQUAL(tokens.m_dropped, std::vector<bool>(12, false), ());
  v2::SearchResult::Parse parse(v2::Tokenizer::kMaxTokens, P::COUNT);
  parse.back() = P::PLACE;
  TEST_EQUAL(GetRange(parse, tokens, {P::PLACE}), TokenRange(9, 10), ());
}
}  // namespace geocoder_v2_tests
