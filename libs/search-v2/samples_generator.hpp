#pragma once

#include "search-v2/search_set.hpp"
#include "search-v2/tokenizer.hpp"

#include "base/cancellable.hpp"

#include <unordered_map>

namespace search::v2
{

/// \brief Search interface for SamplesGenerator
class PredicateGen
{
public:
  /// Cancelled asynchronously from a waiting thread, may be null, @see Search::SetCancellable.
  base::Cancellable const * m_cancellable = nullptr;
  bool IsCancelled() const { return m_cancellable && m_cancellable->IsCancelled(); }

  virtual std::vector<SearchSetPtr> ProcessToken(size_t tokenIdx) = 0;
  virtual uint8_t GetIntersectPriority(PredicateT predicateId) const = 0;
  virtual uint64_t GetIntersectionComplexity(PredicateT predA, uint64_t cmplA, PredicateT predB,
                                             uint64_t cmplB) const = 0;
};

/// \brief Generates search samples based on tokens and predicates.
class SamplesGenerator
{
public:
  explicit SamplesGenerator(PredicateGen & predicateGen, SearchContext & ctx);

  /// @return The loaded set of a predicate of a token of the last query, null when the token has none: the sets
  /// which match nothing are not kept.
  SearchSetPtr GetTokenSet(size_t tokenIdx, PredicateT predicate) const;

  /// @return false If request was cancelled.
  bool PrepareSamples();

  /// @return The tokens which a set of the predicate takes, by their bits, @see PrepareSamples.
  Tokenizer::TokensMask GetTokens(PredicateT predicate) const;

  using SampleT = std::vector<SearchSetPtr>;
  /// The samples of the query in their order, the cheapest first: {the estimated complexity, the id}.
  using Samples = std::vector<std::pair<uint64_t, uint32_t>>;
  Samples const & GetSamples() const { return m_samples; }
  /// The sample by its index in GetSamples().
  /// @param[out] hnIndex  The index of the first house number token of the sample, or -1.
  /// @param[out] parse  The predicate of every query token in the sample.
  /// @return false for a sample which matches nothing: its house number does not parse.
  bool GetSample(size_t index, SampleT & sample, int & hnIndex, SearchResult::Parse & parse);
  /// The family of a sample: the samples of one family share most of their work. It is the street tokens of the
  /// sample by their bits, since the lookups around the streets cost the most and the context keeps them; for a
  /// sample without streets, the predicate of the first intersect priority with its tokens, which its joins start
  /// with.
  std::pair<PredicateT, Tokenizer::TokensMask> GetFamily(size_t index) const;

private:
  bool IsCancelled() const { return m_predicateGen.IsCancelled(); }

  /// Generate sample from permutation id
  /// @param[out] parse  The predicate of every query token in the sample, may be null.
  void GenerateSample(uint32_t sampleId, SampleT & sample, SearchResult::Parse * parse = nullptr) const;

  // buffer to avoid extra allocations on ordering during samples estimation
  struct ReorderBufferT
  {
    SampleT sample;
    std::vector<std::pair<uint64_t, uint32_t>> order;

    void reserve(size_t n)
    {
      sample.reserve(n);
      order.reserve(n);
    }
    void clear()
    {
      sample.clear();
      order.clear();
    }
  };

  /// Sort sample based on predicate intersect priority
  void ReorderSampleForIntersect(SampleT & sample, ReorderBufferT & buffer) const;

  class Continuity;
  // The sample which is being built token by token, with the buffers to estimate it.
  struct SamplesBuilder
  {
    SampleT m_sample;
    SampleT m_ordered;
    ReorderBufferT m_reorderBuffer;
  };
  /// Adds to m_samples the valid samples which start with builder.m_sample and go on from the token.
  /// @param[in] sampleId, idScale  The id of the taken branches and the weight of the token in an id.
  /// @param[in] begin, end  The range of the tokens which the samples take, @see SearchContext::m_skipAnyToken.
  /// @return false If request was cancelled.
  bool AddSamples(SamplesBuilder & builder, size_t tokenIdx, uint32_t sampleId, uint32_t idScale, Continuity continuity,
                  uint32_t numHouseTokens, size_t begin, size_t end);
  uint64_t EstimateSampleComplexity(SampleT const & sample) const;

  /// @return The index of the first house number token of the sample, or -1.
  static int GetHouseTokenIndex(SampleT const & sample);
  /// Replace adjacent HOUSE entries with one multi-token HouseSet, @see HouseSet.
  void MergeHouseTokens(SampleT & sample);

  std::vector<std::vector<SearchSetPtr>> m_branches;
  /// The tokens which a sample may leave out anywhere, @see SearchContext::m_skipAnyToken.
  std::vector<bool> m_rangeGaps;
  Samples m_samples;
  /// The house numbers of several tokens of the query in process, by the bits of their tokens.
  std::unordered_map<uint32_t, SearchSetPtr> m_mergedHouses;

  PredicateGen & m_predicateGen;
  SearchContext & m_ctx;
};
}  // namespace search::v2
