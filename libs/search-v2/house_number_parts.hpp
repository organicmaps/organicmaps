#pragma once

#include "geometry/point2d.hpp"

#include "base/buffer_vector.hpp"
#include "base/string_utils.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace search::v2
{
class SettingsHandle;

namespace hn
{

uint8_t constexpr kNoMatch = 0xFF;
/// The errors of a house without the building part numbers of the query, @see QueryParse::Match.
uint8_t constexpr kPartMatch = 2;
/// The errors of a house which stands in for a missing number, after the ones of QueryParse::Match(): a neighbour of
/// the number, @see QueryParse::GetGap.
uint8_t constexpr kNeighbour = 3;

/// How far a house is from a missing number along the street, by the numbers.
struct Gap
{
  /// The biggest gap, the hundred of numbers of a US block. Where the houses are numbered one by one, a house far below
  /// it is far away already, @see QueryParse::GetMaxGap and GetMissingPoint.
  static uint8_t constexpr kMax = 100;
  /// The number of the other side of the street costs as much more as its width: the next number, across the street, is
  /// 42 m away in New York and 126 m in Saint Petersburg, the one after it 7 m and 53 m.
  static uint8_t constexpr kOtherSide = 4;

  /// From 1 to kMax.
  uint8_t m_value;
  /// The house has a lower number than the missing one.
  bool m_lower;
  /// Another building of the house of the query, "16 к1" for "16 к2".
  bool m_sameHouse = false;
};

/// @return The point of a missing number between the houses of the nearest lower and higher numbers, by their gaps.
/// Of the numbers of 18 cities it is 1 to 32 m from the house itself in the median, the nearest of the two houses is 6
/// to 56 m from it.
m2::PointD GetMissingPoint(m2::PointD const & lower, Gap lowerGap, m2::PointD const & higher, Gap higherGap);

/// House numbers are matched via a canonical PARSE, not raw strings: both sides reduce to
///   [ anchor number | sorted multiset of secondary numbers and single letters ],
/// where building-part words (корпус/лит/стр/bld/...) and all separators
/// ('-', '/', spaces) are dropped. So "16 к2 литВ" == "16к2литв" == "16 корпус 2
/// литера В", and delimiter differences ("84-07" vs "84 07") never matter.
/// Queries may start with a number or a known building-part prefix ("к334", "к334а").
/// Like native search, the leading building part is discarded: "к334" and "334" share an anchor.
class QueryParse
{
public:
  enum class Type : uint8_t
  {
    Number = 0,  // sort order: numbers before letters, @see Match
    Letter = 1,
  };

  struct Tok
  {
    strings::UniString m_val;
    Type m_type;

    bool operator<(Tok const & rhs) const
    {
      if (m_type != rhs.m_type)
        return m_type < rhs.m_type;
      return m_val < rhs.m_val;
    }
  };

  /// @param[in] tokens   Query tokens of one house number, in query order.
  /// @param[in] isPrefix True if the last token is the query's unterminated prefix.
  QueryParse(SettingsHandle const & settings, std::vector<strings::UniString> const & tokens, bool isPrefix);

  bool IsValid() const { return !m_anchor.empty(); }

  /// @return true for a query which a range of numbers or an interpolation line may hold: a plain number, letters
  /// tolerated. A numeric tail is a dashed literal: "10-02" is not the house 10 of the range "3-26". A numeric prefix
  /// in process after the number ("84-0") is such a tail too.
  bool CanBeInRange() const;

  /// Match a data house number (@see SearchContext::GetNormalizedHN).
  /// @param[in] isRange  Tells whether the dashes of the data number join a range there, asked only when a range
  ///                     would match; a range when empty. @see IsBlockNumbered.
  /// @return Errors count or kNoMatch:
  ///  - 0: literal match - equal anchor, query tail included in the data tail
  ///    (data-side extras like an untyped литера are free), or the last number of a range ("14" of "12-14");
  ///  - 1: an interpretation match - a numeric range "A-B" (only when A < B, so
  ///    "84-07" stays literal, and not in the blocks of Queens; a dash of any kind) containing the query anchor,
  ///    of the parity of A and B when they have one, or a conscription '/'-half ("63/17": query "17" matches the
  ///    second half).
  ///    The +1 keeps any literal match ranked above interpretations;
  ///  - kPartMatch: a house without the building part numbers of the query, "115" of "115к2", and one error less with
  ///    all of them but an apartment or a postcode, "11 с3" of "11 с3 202".
  uint8_t Match(SettingsHandle const & settings, std::string const & dataHN,
                std::function<bool()> const & isRange = {}) const;

  /// The gap between the number of the query and a data house number which does not match it, the least one of the
  /// numbers of a list ("12;14"), of the ends of a range (a dash of any kind, like in Match) and of the '/'-halves (the
  /// ones after the first number cost Gap::kOtherSide more: the second number of a corner house is of the other
  /// street). A number with a part ("84-07", "16 к2") goes along the parts of its first number, @see m_part: the houses
  /// of a block have the sides of the street like the numbers, the buildings of a house have none, and another building
  /// is farther than the same one with another letter. The other first numbers cost Gap::kOtherSide more, also when the
  /// part is an apartment or a postcode which no house has: "3958" is 6 from "3960 202".
  /// @param[in] isRange  @see Match. A number with a part is of a block where it is no range.
  /// @return Nothing over Gap::kMax. The letters are not compared: "12" and "12б" are both 1 over "12а".
  std::optional<Gap> GetGap(std::string const & dataHN, std::function<bool()> const & isRange = {}) const;

  /// The biggest gap of a house when there is none on the other side of the number, so that nothing tells the distance
  /// between the numbers, @see GetMissingPoint: a half of the number, 30 at least. "4" is no neighbour of "50", while
  /// "1000" is one of "1090".
  uint8_t GetMaxGap() const;

  strings::UniString m_anchor;
  buffer_vector<Tok, 4> m_tail;  // sorted
  /// The first number after the anchor, in the order of the query, which the sorted tail does not keep: the house of
  /// a block ("07" of "84-07"), the building of a house ("2" of "16 к2 с10"). Empty if none.
  strings::UniString m_part;
  /// A number after the anchor is the one of a building, by its word: "16 к2", not the apartment of "3960 202".
  bool m_hasBuilding = false;
  /// The trailing query prefix, matched by StartsWith: against the anchor when the
  /// query has nothing else, against a tail token otherwise. Empty if none.
  strings::UniString m_prefix;
  bool m_prefixIsAnchor = false;
};

/// True for a token that can continue a house number after a numeric anchor:
/// digits ("07"), a single letter ("E"), or building-part shapes ("к2", "литВ",
/// "корп"). Plain words return false - they must not be swallowed by HN samples.
bool IsContinuationToken(SettingsHandle const & settings, strings::UniString const & token);
/// True for a word of a building part: "корпус", "к", "bldg".
bool IsBuildingPart(SettingsHandle const & settings, strings::UniString const & token);
/// True for an unfinished building-part word: "строе" of "строение". It continues a house number at the end of
/// a query, where the house number parse drops it, @see QueryParse.
bool IsBuildingPartPrefix(SettingsHandle const & settings, strings::UniString const & token);

/// Queens numbers the houses of a street by the blocks of its cross streets: "14-33" is the house 33 of the block 14,
/// never a range, while the first number is less than the second one in a tenth of them. The box of these houses holds
/// a few houses of Brooklyn and the Bronx too, fewer than 200 of them with a dash.
/// Hawaii numbers them by the districts of an island: "94-1024" of Oahu is the house 1024 of the district 94. A
/// quarter of the houses of the state have such a number (87 thousand of 334 on the map of 261221), with the first
/// number less than the second one in 96% of them, and none of them is a range.
/// @param[in] ll  The point of a house, x is the longitude and y the latitude.
bool IsBlockNumbered(m2::PointD const & ll);

}  // namespace hn
}  // namespace search::v2
