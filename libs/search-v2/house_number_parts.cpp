#include "search-v2/house_number_parts.hpp"

#include "search-v2/settings.hpp"

#include "base/stl_helpers.hpp"

#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>

using namespace strings;

namespace search::v2
{
namespace hn
{
// Building parts come from built-in settings per language: full words and abbreviations
// ("building_parts" / "building_part_prefixes") are matched exactly; abbreviations
// may also glue a single litera letter ("литТ" -> лит + Т), full words may not -
// otherwise Russian case endings misclassify ("дома" is NOT дом + а).
bool IsBuildingPart(SettingsHandle const & settings, UniString const & s)
{
  for (auto const & lang : settings)
  {
    if (lang.m_buildingParts.find(s) != lang.m_buildingParts.end())
      return true;

    auto const & prefixes = lang.m_buildingPartPrefixes;
    if (base::IsExist(prefixes, s))
      return true;
  }
  return false;
}

namespace
{
// "литТ"-style glued letter: the run is an abbreviation plus exactly one letter.
// Prefixes are sorted longest-first, so "корп" wins over "кор".
bool SplitGluedLetter(SettingsHandle const & settings, UniString const & run, UniString & part)
{
  for (auto const & lang : settings)
  {
    for (auto const & p : lang.m_buildingPartPrefixes)
    {
      if (run.size() == p.size() + 1 && StartsWith(run, p))
      {
        part = p;
        return true;
      }
    }
  }
  return false;
}

enum class TokType : uint8_t
{
  Number,
  Letter,
  BuildingPart,
  String,  // an unrecognized word - never part of a house number
};

struct RawTok
{
  UniString m_val;
  TokType m_type;
};

using ToksT = buffer_vector<RawTok, 8>;

// A dash of any kind joins the numbers of a range like '-': "12–14" with an en dash, "12−14" with a minus.
bool IsDash(UniChar c)
{
  return c == '-' || (c >= 0x2010 && c <= 0x2015) || c == 0x2212 || c == 0xFE58 || c == 0xFE63 || c == 0xFF0D;
}

bool HasDash(std::string const & s)
{
  if (s.find('-') != std::string::npos)
    return true;
  // The other dashes are not ASCII.
  if (base::AllOf(s, [](char c) { return static_cast<unsigned char>(c) < 0x80; }))
    return false;
  auto const uni = MakeUniString(s);
  return base::AnyOf(uni, IsDash);
}

// ASCII punctuation and the dashes are separators; digits and any letter (incl. non-ASCII) are not.
bool IsSeparatorChar(UniChar c)
{
  if (IsDash(c))
    return true;
  if (c >= 0x80 || strings::IsASCIIDigit(c))
    return false;
  return !(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z');
}

// Split a normalized string into typed char-class runs: digits, letter runs
// (classified by the building-parts vocabulary), everything else = separator.
// "123б" needs no explicit separator; "литв" becomes лит + в.
template <class SepFnT>
void TokenizeImpl(SettingsHandle const & settings, UniString const & s, ToksT & toks, SepFnT && onSeparator)
{
  size_t i = 0;
  size_t const count = s.size();
  while (i < count)
  {
    UniChar const c = s[i];
    if (strings::IsASCIIDigit(c))
    {
      size_t const beg = i;
      while (i < count && strings::IsASCIIDigit(s[i]))
        ++i;
      toks.push_back({UniString(s.begin() + beg, s.begin() + i), TokType::Number});
    }
    else if (IsSeparatorChar(c))
    {
      onSeparator(IsDash(c) ? UniChar('-') : c);
      ++i;
    }
    else
    {
      size_t const beg = i;
      while (i < count && !strings::IsASCIIDigit(s[i]) && !IsSeparatorChar(s[i]))
        ++i;
      UniString run(s.begin() + beg, s.begin() + i);

      UniString part;
      if (IsBuildingPart(settings, run))
      {
        // A single-char part ("к"/"с") is ambiguous; resolved by the next token.
        toks.push_back({std::move(run), TokType::BuildingPart});
      }
      else if (run.size() == 1)
      {
        toks.push_back({std::move(run), TokType::Letter});
      }
      else if (SplitGluedLetter(settings, run, part))
      {
        toks.push_back({std::move(part), TokType::BuildingPart});
        toks.push_back({UniString(run.end() - 1, run.end()), TokType::Letter});
      }
      else
      {
        toks.push_back({std::move(run), TokType::String});
      }
    }
  }
}

// Resolve single "к"/"с": BuildingPart before a Number, Letter otherwise.
void ResolveAmbiguity(ToksT & toks)
{
  for (size_t i = 0; i < toks.size(); ++i)
  {
    if (toks[i].m_type == TokType::BuildingPart && toks[i].m_val.size() == 1)
    {
      if (i + 1 >= toks.size() || toks[i + 1].m_type != TokType::Number)
        toks[i].m_type = TokType::Letter;
    }
  }
}

bool HasSupportedStart(ToksT const & toks)
{
  if (toks.empty())
    return false;
  if (toks.front().m_type == TokType::Number)
    return true;

  // A building part before the number, like BN and BNL of native house_numbers_matcher g_patterns, and the rest of
  // the house number after them as after a number: "к339б с1" of Zelenograd, which numbers its houses by the корпус.
  // B must already be a known building part; arbitrary letters/words cannot expose a numeric anchor.
  return toks.size() >= 2 && toks[0].m_type == TokType::BuildingPart && toks[1].m_type == TokType::Number;
}

// Normal form of one token stream: anchor = first Number; tail = the following
// Numbers and Letters, sorted; BuildingParts and Strings are dropped.
struct Parse
{
  UniString m_anchor;
  buffer_vector<QueryParse::Tok, 4> m_tail;

  bool IsValid() const { return !m_anchor.empty(); }
};

Parse MakeNF(ToksT const & toks)
{
  Parse nf;
  size_t i = 0;
  while (i < toks.size() && toks[i].m_type != TokType::Number)
    ++i;
  if (i == toks.size())
    return nf;

  nf.m_anchor = toks[i].m_val;
  for (++i; i < toks.size(); ++i)
    if (toks[i].m_type == TokType::Number)
      nf.m_tail.push_back({toks[i].m_val, QueryParse::Type::Number});
    else if (toks[i].m_type == TokType::Letter)
      nf.m_tail.push_back({toks[i].m_val, QueryParse::Type::Letter});
  std::sort(nf.m_tail.begin(), nf.m_tail.end());
  return nf;
}

bool ToUInt(UniString const & s, uint64_t & res)
{
  // Bound the length: no real house number needs more digits.
  if (s.empty() || s.size() > 10)
    return false;
  res = 0;
  for (UniChar const c : s)
  {
    if (!strings::IsASCIIDigit(c))
      return false;
    res = res * 10 + (c - '0');
  }
  return true;
}

/// One data group ("12" of "12;14"), with the structure needed for the range and
/// conscription interpretations.
struct DataGroup
{
  Parse m_nf;                      // the whole-group normal form
  buffer_vector<Parse, 2> m_alts;  // conscription '/'-halves (2nd+)
  bool m_isRange = false;          // exactly "A-B" with A < B
  uint64_t m_lo = 0, m_hi = 0;
};

void ParseDataGroup(SettingsHandle const & settings, UniString const & group, DataGroup & res)
{
  ToksT toks;
  size_t numHyphens = 0, numSlashes = 0, numOther = 0;
  buffer_vector<size_t, 2> slashPos;  // token index after each '/'

  TokenizeImpl(settings, group, toks, [&](UniChar c)
  {
    if (c == '-')
      ++numHyphens;
    else if (c == '/')
    {
      ++numSlashes;
      slashPos.push_back(toks.size());
    }
    else
      ++numOther;
  });
  ResolveAmbiguity(toks);

  res.m_nf = MakeNF(toks);

  // Range interpretation: exactly two numbers joined by one '-', no letters
  // ("1-10а" stays literal); building-part words are tolerated ("дом 5-10").
  size_t numbers = 0, letters = 0;
  for (auto const & t : toks)
  {
    numbers += (t.m_type == TokType::Number);
    letters += (t.m_type == TokType::Letter);
  }
  if (numHyphens == 1 && numSlashes == 0 && numbers == 2 && letters == 0)
  {
    uint64_t lo, hi;
    if (ToUInt(res.m_nf.m_anchor, lo) && ToUInt(res.m_nf.m_tail[0].m_val, hi) && lo < hi)
    {
      res.m_isRange = true;
      res.m_lo = lo;
      res.m_hi = hi;
    }
  }

  // Conscription halves: an NF per '/' remainder ("63/17 литТ" -> [17 | т]).
  for (size_t const pos : slashPos)
  {
    if (pos < toks.size() && toks[pos].m_type == TokType::Number)
    {
      ToksT half(toks.begin() + pos, toks.end());
      res.m_alts.push_back(MakeNF(half));
    }
  }
}

bool IsGroupSeparator(UniChar c)
{
  return c == ',' || c == ';' || c == '|' || c == '+';
}

/// What joins two numbers of a data group, with other separators around it, like ParseDataGroup takes them: one dash
/// of any kind makes a range ("12-16", "12 – 16"), one slash a corner or a conscription number ("12/4").
enum class Joint : uint8_t
{
  Other,
  Dash,
  Slash,
};

Joint GetJoint(std::string_view joint)
{
  // The usual ones need no decoding.
  if (joint == "-")
    return Joint::Dash;
  if (joint == "/")
    return Joint::Slash;

  size_t dashes = 0, slashes = 0;
  for (UniChar const c : MakeUniString(joint))
    if (IsDash(c))
      ++dashes;
    else if (c == '/')
      ++slashes;
    else if (!IsSeparatorChar(c))
      return Joint::Other;
  if (dashes + slashes != 1)
    return Joint::Other;
  return dashes == 1 ? Joint::Dash : Joint::Slash;
}

/// Literal match: equal anchor (prefix for a trailing anchor prefix) + every query
/// tail token consumed by a distinct data tail token; data-side extras are free.
bool MatchLiteral(Parse const & data, QueryParse const & query)
{
  if (!data.IsValid())
    return false;

  if (query.m_prefixIsAnchor)
  {
    if (!StartsWith(data.m_anchor, query.m_prefix))
      return false;
  }
  else if (data.m_anchor != query.m_anchor)
    return false;

  // Both tails are sorted; consume greedily, remembering what was used so the
  // trailing prefix below can probe ALL unconsumed tokens (the prefix piece may
  // sort before an already-consumed one: "16 с5 к2|" typing state).
  if (data.m_tail.size() > 32)  // sanity cap, no real house number is that long
    return false;
  uint32_t used = 0;
  size_t i = 0;
  for (auto const & q : query.m_tail)
  {
    while (i < data.m_tail.size() && data.m_tail[i] < q)
      ++i;
    if (i == data.m_tail.size() || q < data.m_tail[i])
      return false;
    used |= (1u << i);
    ++i;
  }

  // The trailing tail prefix must start some unconsumed data tail token.
  if (!query.m_prefix.empty() && !query.m_prefixIsAnchor)
  {
    for (size_t j = 0; j < data.m_tail.size(); ++j)
      if (!(used & (1u << j)) && StartsWith(data.m_tail[j].m_val, query.m_prefix))
        return true;
    return false;
  }

  return true;
}

/// A house without some numbers of the query, like native search: "115к2" finds "115" when there is no "115к2". A
/// letter is another house: "334а" is not "334".
/// @return kPartMatch for a house without parts, less for the one with all the parts of the query but an apartment or
/// a postcode: "11 с3" goes before "11" for "11 с3 202", and "339б" is not "339б с1". Its errors keep the literal match
/// above it.
uint8_t MatchPart(Parse const & data, QueryParse const & query)
{
  if (query.m_prefixIsAnchor || data.m_anchor != query.m_anchor || (query.m_tail.empty() && query.m_prefix.empty()) ||
      !base::AllOf(query.m_prefix, strings::IsASCIIDigit<UniChar>))
    return kNoMatch;

  // A shorter number may be the one of a building: the query has no "с" of "339б с 1", a stop word.
  size_t constexpr kMinApartmentSize = 3;
  // Both tails are sorted: the ones which the house has not are numbers.
  bool withoutBuilding = !query.m_prefix.empty() && query.m_prefix.size() < kMinApartmentSize;
  auto it = data.m_tail.begin();
  for (auto const & q : query.m_tail)
    if (it != data.m_tail.end() && !(q < *it) && !(*it < q))
      ++it;
    else if (q.m_type != QueryParse::Type::Number)
      return kNoMatch;
    else
      withoutBuilding = withoutBuilding || q.m_val.size() < kMinApartmentSize;
  if (data.m_tail.empty())
    return kPartMatch;
  return it == data.m_tail.end() && !withoutBuilding ? kPartMatch - 1 : kNoMatch;
}

}  // namespace

QueryParse::QueryParse(SettingsHandle const & settings, std::vector<UniString> const & tokens, bool isPrefix)
{
  ToksT toks;
  for (auto const & t : tokens)
    TokenizeImpl(settings, t, toks, [](UniChar) {});
  ResolveAmbiguity(toks);
  if (!HasSupportedStart(toks))
    return;

  // The unterminated trailing token: pop its last piece for StartsWith matching;
  // an unfinished building part ("39 строе") simply drops, like a complete one.
  if (isPrefix)
  {
    RawTok last = std::move(toks.back());
    toks.pop_back();
    if (last.m_type == TokType::Number || last.m_type == TokType::Letter)
    {
      m_prefix = std::move(last.m_val);
      m_prefixIsAnchor =
          std::none_of(toks.begin(), toks.end(), [](RawTok const & t) { return t.m_type == TokType::Number; });
    }
    else if (last.m_type == TokType::String && !IsBuildingPartPrefix(settings, last.m_val))
    {
      // Any other unfinished word is a word, like the complete one below: "5th" typed up to here.
      return;
    }
  }

  // An unrecognized word makes the whole query a non-house-number: "5th"/"125th"
  // must NOT resurrect as the bare anchor and match every house "5"/"125" -
  // ordinal street tokens must not create house-number samples.
  // Data-side parsing stays tolerant, this is a query-side rule only.
  if (base::AnyOf(toks, [](RawTok const & t) { return t.m_type == TokType::String; }))
    return;

  Parse const nf = MakeNF(toks);
  m_anchor = nf.m_anchor;
  m_tail = nf.m_tail;
  auto const isNumber = [](RawTok const & t) { return t.m_type == TokType::Number; };
  auto it = std::find_if(toks.begin(), toks.end(), isNumber);
  while (it != toks.end() && (it = std::find_if(it + 1, toks.end(), isNumber)) != toks.end())
  {
    if (m_part.empty())
      m_part = it->m_val;
    m_hasBuilding = m_hasBuilding || (it - 1)->m_type == TokType::BuildingPart;
  }

  // A pure prefix query ("8...") has no complete anchor yet.
  if (m_anchor.empty() && m_prefixIsAnchor)
    m_anchor = m_prefix;
}

bool QueryParse::CanBeInRange() const
{
  return !base::AnyOf(m_tail, [](Tok const & t) { return t.m_type == Type::Number; }) &&
         (m_prefix.empty() || m_prefixIsAnchor || !strings::IsASCIIDigit(m_prefix[0]));
}

uint8_t QueryParse::Match(SettingsHandle const & settings, std::string const & dataHN,
                          std::function<bool()> const & isRange) const
{
  QueryParse const & query = *this;
  if (!query.IsValid() || dataHN.empty())
    return kNoMatch;

  bool const rangeableQuery = query.CanBeInRange();

  // Fast pre-check: when neither lists/corners (",;|+/") nor a range interpretation
  // can apply, only literal anchor matching remains, so a different first digit
  // rejects without parsing. Queens streets are all dashed - this is the hot path.
  char const q0 = char(query.m_prefixIsAnchor ? query.m_prefix[0] : query.m_anchor[0]);
  if (dataHN[0] >= '0' && dataHN[0] <= '9' && dataHN[0] != q0 && dataHN.find_first_of(",;|+/") == std::string::npos &&
      (!rangeableQuery || !HasDash(dataHN)))
    return kNoMatch;

  UniString const uniHN = MakeUniString(dataHN);

  uint8_t best = kNoMatch;
  size_t beg = 0;
  for (size_t i = 0; i <= uniHN.size(); ++i)
  {
    if (i != uniHN.size() && !IsGroupSeparator(uniHN[i]))
      continue;

    if (i > beg)
    {
      UniString const group(uniHN.begin() + beg, uniHN.begin() + i);

      DataGroup dg;
      ParseDataGroup(settings, group, dg);

      if (MatchLiteral(dg.m_nf, query))
        return 0;

      best = std::min(best, MatchPart(dg.m_nf, query));

      if (best > 1)
      {
        // Range interpretation: the query anchor inside [lo, hi]; query letters
        // are tolerated like in a literal match ("25B" hits "20-30"). The ends of one parity are a side of the
        // street, like an even or odd interpolation: 13 is not in "12-14", while "12-15" has every number.
        if (dg.m_isRange && rangeableQuery)
        {
          uint64_t q;
          if (ToUInt(query.m_prefixIsAnchor ? query.m_prefix : query.m_anchor, q) && dg.m_lo <= q && q <= dg.m_hi &&
              (dg.m_lo % 2 != dg.m_hi % 2 || q % 2 == dg.m_lo % 2) && (!isRange || isRange()))
          {
            // The last number is the house too, like the first one: "14" of "12-14".
            if (q == dg.m_hi && query.m_tail.empty() && (query.m_prefix.empty() || query.m_prefixIsAnchor))
              return 0;
            best = 1;
          }
        }

        for (auto const & alt : dg.m_alts)
          if (MatchLiteral(alt, query))
            best = 1;
      }
    }
    beg = i + 1;
  }

  return best;
}

std::optional<Gap> QueryParse::GetGap(std::string const & dataHN, std::function<bool()> const & isRange) const
{
  uint64_t number, part = 0;
  if (!ToUInt(m_anchor, number))
    return {};
  bool const hasPart = !m_part.empty();
  if (hasPart && !ToUInt(m_part, part))
    return {};

  // Asked once, for a house which has a range or a part.
  std::optional<bool> range;
  auto const isRangeHN = [&]
  {
    if (!range)
      range = !isRange || isRange();
    return *range;
  };

  std::optional<Gap> best;
  // @param[in] sides  An odd difference is a number of the other side of the street.
  // @param[in] sameHouse  The numbers are the ones of the buildings of one house.
  auto const add = [&best](uint64_t missing, uint64_t house, uint64_t extra, bool sides = true, bool sameHouse = false)
  {
    uint64_t const diff = std::max(missing, house) - std::min(missing, house);
    // The house has another letter then, and another building is farther than it.
    if (diff == 0)
      extra = 1;
    else if (!sides)
      ++extra;
    uint64_t const gap = diff + (sides && diff % 2 != 0 ? Gap::kOtherSide : 0) + extra;
    if (gap <= Gap::kMax && (!best || gap < best->m_value))
      best = Gap{static_cast<uint8_t>(gap), house < missing, sameHouse};
  };

  // This is asked for every house of a street without the number: only the numbers are read, not the tokens.
  size_t pos = 0;
  while (pos < dataHN.size())
  {
    // The first two numbers of a group of the list, with what joins them.
    uint64_t numbers[2] = {};
    size_t count = 0;
    size_t numberEnd = 0;
    std::string_view joint;
    bool valid = true;
    for (; pos < dataHN.size() && !IsGroupSeparator(static_cast<unsigned char>(dataHN[pos])); ++pos)
    {
      if (count == std::size(numbers) || !strings::IsASCIIDigit(dataHN[pos]))
        continue;
      if (count != 0)
        joint = std::string_view(dataHN).substr(numberEnd, pos - numberEnd);
      auto const begin = pos;
      for (; pos < dataHN.size() && strings::IsASCIIDigit(dataHN[pos]); ++pos)
        numbers[count] = numbers[count] * 10 + (dataHN[pos] - '0');
      // No real house number is that long, @see ToUInt: the group is no number.
      valid = valid && pos - begin <= 10;
      ++count;
      numberEnd = pos;
      --pos;
    }
    ++pos;

    if (count == 0 || !valid)
      continue;
    if (hasPart)
    {
      if (numbers[0] == number)
        add(part, numbers[1], 0, !isRangeHN() /* sides */, m_hasBuilding /* sameHouse */);
      else
        add(number, numbers[0], Gap::kOtherSide);
      continue;
    }
    add(number, numbers[0], 0);
    if (count != 2)
      continue;
    auto const kind = GetJoint(joint);
    if (kind == Joint::Dash && numbers[0] < numbers[1] && isRangeHN())
      add(number, numbers[1], 0);
    else if (kind == Joint::Slash)
      add(number, numbers[1], Gap::kOtherSide);
  }
  return best;
}

uint8_t QueryParse::GetMaxGap() const
{
  uint64_t constexpr kMin = 30;
  uint64_t number = 0;
  ToUInt(m_anchor, number);
  return static_cast<uint8_t>(std::clamp<uint64_t>(number / 2, kMin, Gap::kMax));
}

m2::PointD GetMissingPoint(m2::PointD const & lower, Gap lowerGap, m2::PointD const & higher, Gap higherGap)
{
  return lower + (higher - lower) * (static_cast<double>(lowerGap.m_value) / (lowerGap.m_value + higherGap.m_value));
}

bool IsBuildingPartPrefix(SettingsHandle const & settings, UniString const & token)
{
  size_t constexpr kMinPrefix = 2;
  if (token.size() < kMinPrefix)
    return false;
  for (auto const & s : settings)
    for (auto const & part : s.m_buildingParts)
      if (StartsWith(part, token))
        return true;
  return false;
}

bool IsBlockNumbered(m2::PointD const & ll)
{
  // Queens, then Hawaii.
  return (ll.x >= -73.965 && ll.x <= -73.715 && ll.y >= 40.55 && ll.y <= 40.805) ||
         (ll.x >= -160.3 && ll.x <= -154.7 && ll.y >= 18.8 && ll.y <= 22.3);
}

bool IsContinuationToken(SettingsHandle const & settings, UniString const & token)
{
  ToksT toks;
  bool hasOther = false;
  TokenizeImpl(settings, token, toks, [&](UniChar) { hasOther = true; });
  ResolveAmbiguity(toks);

  if (hasOther || toks.empty())
    return false;

  for (auto const & t : toks)
    if (t.m_type == TokType::String)
      return false;
  return true;
}

}  // namespace hn
}  // namespace search::v2
