#pragma once

#include "search-v2/search_set.hpp"

#include <array>
#include <memory>
#include <string>

namespace search::v2
{
class PlacesContext;
class StreetsContext;
struct SearchContextFull;

// The holders of the postcodes of a token within their partitions, before address matching: of the postcodes
// which start with the token, and of the ones which start some tokens before it and go on with it, "KT1 2AB".
// The index has the tokens of a postcode joined from the first one, so the tokens of a query make a postcode
// in a row, and the tokens of different postcodes of a holder make none.
class PostcodeSet : public SearchSet
{
public:
  using Data = FinalSet::Data;
  using TypedData = std::array<Data, 3>;

  // Like the v1 search, @see search::GetMaxNumTokensInPostcode().
  static constexpr size_t kMaxTokens = 3;
  // A postcode in process is completed from this length: a shorter one is a complete fragment.
  static constexpr size_t kMinPrefixLength = 4;

  PostcodeSet(size_t tokenIdx, StreetsContext & streets, PlacesContext const & places);

  void Load() override;
  uint64_t EstimateComplexity() override;
  bool NeedToProcess() const override;

  /// @return The holders of the postcodes which start with the first token of the set.
  Data const & Get(Type type) const { return m_postcodes.m_ids[type]; }
  /// @return The holders of the postcodes of \a first which go on with the token of this set: none if
  /// the tokens of \a first are not the ones before it.
  std::shared_ptr<PostcodeSet> Continue(PostcodeSet const & first) const;
  /// @return The set of the holders of a type for the joins of an address, null without holders: the same set
  /// for every sample, so the samples share its joins.
  std::shared_ptr<FinalSet> GetResultSet(Type type) const;

  /// The holders of the postcodes of a key by their types: of the postcode which is the key, and of the ones which
  /// start with it unless \a exact or they are too many.
  static void LoadHolders(SearchContextFull const & ctx, std::string const & key, bool exact, TypedData & holders);

private:
  struct Postcodes
  {
    // The tokens of the postcodes, joined.
    std::string m_key;
    TypedData m_ids;
  };

  void Load(Postcodes & postcodes) const;

  StreetsContext & m_streets;
  PlacesContext const & m_places;
  // Of the tokens from the first one of the set.
  Postcodes m_postcodes;
  // Of the tokens from the one before the token of the set, from the one before that one.
  std::array<Postcodes, kMaxTokens - 1> m_continued;

  /// @name Cache of the result sets by their types, made for the first sample which asks, @see GetResultSet.
  /// @{
  mutable std::array<std::shared_ptr<FinalSet>, 3> m_resultSets;
  mutable std::array<bool, 3> m_resultSetsMade = {};
  /// @}
};
}  // namespace search::v2
