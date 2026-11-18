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
  TEST(tokens.m_processor == (std::vector<std::optional<size_t>>{0, 1, 4}), (tokens.m_processor.size()));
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
}  // namespace geocoder_v2_tests
