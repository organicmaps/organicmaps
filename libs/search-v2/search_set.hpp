#pragma once

#include "search-v2/ids_set.hpp"
#include "search-v2/search_result.hpp"

#include "geometry/rect2d.hpp"

#include "base/math.hpp"
#include "base/string_utils.hpp"

#include <memory>
#include <string_view>
#include <typeindex>

namespace search::v2
{

class SearchSet;
using SearchSetPtr = std::shared_ptr<SearchSet>;

void AssignFromCache(SearchSetPtr & dest, SearchSetPtr cached);

class SearchSet
{
public:
  SearchSet(size_t tokenIdx, SearchContext const & ctx);
  virtual ~SearchSet() = default;

  /// @return true if the set has more candidates than the next joins should take: the viewport cuts them,
  /// @see CutByViewport.
  virtual bool NeedToFilter() const;

  virtual bool NeedToProcess() const;

  /// Called when the set is too big to be processed as-is (NeedToProcess failed).
  /// @return A shrunk-to-the-most-relevant-candidates REPLACEMENT (each set kind
  /// knows its own policy) or nullptr to keep the set - the whole interpretation is
  /// dropped then. Sets are shared between samples and cached between queries, so
  /// implementations must copy, never mutate in place.
  virtual SearchSetPtr Refine(m2::PointD const & /* pivot */) { return nullptr; }

  virtual void Load() = 0;

  virtual uint64_t EstimateComplexity() = 0;
  /// @return false if the set has the candidates of another map only, @see BasePlaceSet::GetWorld.
  virtual bool HasOwnCandidates() { return EstimateComplexity() > 0; }

  PredicateT GetPredicateId() const;
  /// @return true if the set names a place or qualifies one: a sample of a part of the query takes such sets
  /// only, @see SearchContext::m_skipAnyToken.
  virtual bool NamesPlace() const { return m_predicateId == PredicateT::PLACE || m_predicateId == PredicateT::STATE; }

  using StringT = strings::UniString;
  StringT const & GetToken() const;
  std::string const & GetTokenUtf8() const;

  /// Total length of the query tokens this set consumes - the unconsumed-chars
  /// error penalty in ProcessSample builds on it. Multi-token sets (the merged
  /// house number) must report ALL their tokens, not just the anchor one.
  virtual size_t GetTokensSize() const { return GetToken().size(); }

  /// @return true for the full token, false - for prefix.
  bool IsToken() const;

  inline size_t GetTokenIdx() const { return m_tokenIdx; }

  bool ShouldProcessCandidates(size_t count, size_t optimalCount, size_t allCount) const
  {
    return (count > 0 && (count <= optimalCount || count < allCount * 0.03));
  }

  struct Key
  {
    StringT m_token;
    PredicateT m_type;
    bool m_isToken;
    // Cached values are whole sets: equal predicates can have different ID spaces.
    std::type_index m_setType;

    bool operator==(Key const &) const = default;
  };

  virtual Key GetCacheKey() const { return {GetToken(), m_predicateId, IsToken(), typeid(*this)}; }

protected:
  friend void AssignFromCache(SearchSetPtr & dest, SearchSetPtr cached);

  size_t m_tokenIdx;
  SearchContext const & m_ctx;
  bool m_loaded;
  PredicateT m_predicateId;
};

class FinalSet : public SearchSet
{
public:
  using CommonID = SearchResult::CommonID;
  // IDs belong to GetResultType()'s partition.
  using Data = idset::VectorWithErrors<CommonID>;

  FinalSet(size_t tokenIdx, SearchContext const & ctx) : SearchSet(tokenIdx, ctx) {}

  virtual FinalSet * MakeCopy(Data & ids) const = 0;

  virtual uint64_t EstimateComplexity() override
  {
    Load();
    return m_IDs.size();
  }

  virtual bool NeedToProcess() const override { return m_IDs.size() > 0; }

  virtual Type GetResultType() const = 0;

  Data const & Get() const { return m_IDs; }

  /// Keeps only the minimal-error candidates: dropping the whole interpretation
  /// would lose exact matches under the fuzzy flood - "landstrasse" with 2 errors
  /// matches the big street families "langstrasse" and "sandstrasse",
  /// while the exact street has a single segment.
  SearchSetPtr Refine(m2::PointD const & /* pivot */) override
  {
    uint8_t minErr = std::numeric_limits<uint8_t>::max();
    for (auto const e : m_IDs)
      minErr = std::min(minErr, e.GetErrors());

    Data reduced;
    for (auto const e : m_IDs)
      if (e.GetErrors() == minErr)
        reduced(e);

    reduced.CheckNormalized();
    return SearchSetPtr(MakeCopy(reduced));
  }

  template <class FnT>
  void ForEachID(FnT && fn)
  {
    for (auto const e : m_IDs)
      fn(e);
  }

  size_t GetCount() const { return m_IDs.size(); }

protected:
  template <class IsValid>
  void FilterFeatureIds(IsValid && isValid)
  {
    m_IDs.CheckNormalized();
    Data filtered;
    for (auto const candidate : m_IDs)
      if (isValid(candidate.Get()))
        filtered(candidate);
    filtered.CheckNormalized();
    m_IDs.swap(filtered);
  }

  Data m_IDs;
};

}  // namespace search::v2

namespace std
{
template <>
struct hash<search::v2::SearchSet::Key>
{
  size_t operator()(search::v2::SearchSet::Key const & key) const
  {
    std::basic_string_view<strings::UniChar> const token(key.m_token.data(), key.m_token.size());
    return math::Hash(token, math::Hash(key.m_type, math::Hash(key.m_isToken, key.m_setType)));
  }
};
}  // namespace std
