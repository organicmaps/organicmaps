#include "search-v2/search_set.hpp"

#include "search-v2/search_context.hpp"

namespace search::v2
{

void AssignFromCache(SearchSetPtr & dest, SearchSetPtr cached)
{
  size_t const tokenIdx = dest->m_tokenIdx;
  dest = std::move(cached);
  dest->m_tokenIdx = tokenIdx;
}

SearchSet::SearchSet(size_t tokenIdx, SearchContext const & ctx)
  : m_tokenIdx(tokenIdx)
  , m_ctx(ctx)
  , m_loaded(false)
  , m_predicateId(PredicateT::UNKNOWN)
{}

bool SearchSet::NeedToFilter() const
{
  return false;
}

bool SearchSet::NeedToProcess() const
{
  return true;
}

PredicateT SearchSet::GetPredicateId() const
{
  return m_predicateId;
}

SearchSet::StringT const & SearchSet::GetToken() const
{
  return m_ctx.m_tokenizer.GetToken(m_tokenIdx);
}

std::string const & SearchSet::GetTokenUtf8() const
{
  return m_ctx.m_tokenizer.GetTokenUtf8(m_tokenIdx);
}

bool SearchSet::IsToken() const
{
  return !m_ctx.m_tokenizer.IsPrefix(m_tokenIdx);
}

}  // namespace search::v2
