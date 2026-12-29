#pragma once

#include "indexer/search_delimiters.hpp"

#include "search/common.hpp"
#include "search/result.hpp"

#include "base/string_utils.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>

namespace search
{
template <typename LowTokensIter, typename F>
void SearchStringTokensIntersectionRanges(std::string const & s, LowTokensIter itLowBeg, LowTokensIter itLowEnd, F && f)
{
  Delimiters isDelimiter;
  auto const str = strings::MakeUniString(s);
  // Android, iOS and Qt all index the displayed text in UTF-16 code units.
  size_t pos = 0;
  size_t offset = 0;
  auto const advance = [&] { offset += str[pos++] > 0xffff ? 2 : 1; };
  while (pos < str.size())
  {
    while (pos < str.size() && isDelimiter(str[pos]))
      advance();
    if (pos == str.size() || offset > std::numeric_limits<uint16_t>::max())
      break;

    size_t const beg = pos;
    size_t const start = offset;
    while (pos < str.size() && !isDelimiter(str[pos]))
      advance();

    strings::UniString const token(str.begin() + beg, str.begin() + pos);
    size_t length = 0;
    for (auto itLow = itLowBeg; itLow != itLowEnd; ++itLow)
      length = std::max(length, strings::CountNormLowerSymbols(token, *itLow));
    if (length == 0)
      continue;
    length += std::count_if(token.begin(), token.begin() + length, [](auto c) { return c > 0xffff; });
    if (length <= std::numeric_limits<uint16_t>::max())
      f(std::pair<uint16_t, uint16_t>(start, length));
  }
}

// Adds to |res| the ranges that match the query tokens and, therefore, should be highlighted.
// The query is passed in |tokens| and |prefix|.
void HighlightResult(QueryTokens const & tokens, strings::UniString const & prefix, Result & res);
}  // namespace search
