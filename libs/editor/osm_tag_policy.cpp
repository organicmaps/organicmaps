#include "editor/osm_tag_policy.hpp"

#include "editor/xml_feature.hpp"

#include "indexer/classificator.hpp"
#include "indexer/osm_value_format.hpp"
#include "indexer/validate_and_format_contacts.hpp"

#include "opening_hours/opening_hours.hpp"

#include "base/assert.hpp"
#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <span>
#include <vector>

namespace editor
{
namespace
{
std::string_view constexpr kCuisineKey = "cuisine";
std::string_view constexpr kHouseNumberKey = "addr:housenumber";
std::string_view constexpr kLocalNamePrefix = "name:";

// OSM separates the values of a multi-valued tag with ';'. A cuisine is also split on ',' - by the
// generator (osm2type.cpp), so the editor has to do the same or a cuisine listed after a comma would
// not be a token of its own and could not be taken away.
constexpr char const * kTokenSeparators = ";";
constexpr char const * kCuisineTokenSeparators = ",;";

using Canonicalizer = std::string (*)(std::string);
using Comparator = bool (*)(std::string_view, std::string_view);

template <auto Formatter>
std::string FormatReadOnly(std::string value)
{
  return Formatter(value);
}

// Identity: the generator stores this tag verbatim today (osm2meta.cpp).
// If import-time normalization is ever added for this field - trimming,
// case folding, Unicode normalization, reformatting - add the same function
// here. The upload guard compares old_value, which is in the MWM value
// domain, against the canonicalized server value; if the two stop agreeing,
// ordinary edits start being reported as third-party conflicts.
std::string Identity(std::string v)
{
  return v;
}

std::string CanonicalizeWifi(std::string value)
{
  if (value == "yes" || value == "free")
    return "wlan";
  return value == "no" ? "no" : "";
}

std::string CanonicalizeDiet(std::string value)
{
  return value == "yes" || value == "only" ? "yes" : "";
}

std::string CanonicalizeDenomination(std::string value)
{
  if (value == "latter_day_saints")
    return "mormon";
  return value;
}

bool OpeningHoursEquivalent(std::string_view a, std::string_view b)
{
  osmoh::OpeningHours const lhs{a}, rhs{b};
  // Rule order is significant in the OSM grammar.
  return lhs.IsValid() && rhs.IsValid() && lhs == rhs;
}

// The generator normalizes every cuisine token (osm::NormalizeCuisineToken) and OM keeps the ones it
// has a classifier type for, losing the rest, so the MWM value is a set rather than a string. Sorted
// instead of following the classifier's type order: reproducing that order is not needed to tell an
// edit from a reformatting, and both sides are canonicalized.
std::string CanonicalizeCuisines(std::string const & v)
{
  Classificator const & cl = classif();
  std::vector<std::string> known;
  for (std::string_view const token : strings::Tokenize(v, kCuisineTokenSeparators))
  {
    auto normalized = osm::NormalizeCuisineToken(token);
    // The journal represents these types as separate diet:* fields.
    if (!normalized.empty() && normalized != "vegetarian" && normalized != "vegan" &&
        cl.GetTypeByPathSafe({kCuisineKey, normalized}) != Classificator::INVALID_TYPE)
      known.push_back(std::move(normalized));
  }
  base::SortUnique(known);
  return strings::JoinStrings(known, kTokenSeparators);
}

// One of the OSM keys that can hold a field.
struct FieldAlias
{
  std::string_view m_key;
  Canonicalizer m_canonicalize = nullptr;

  // OM never writes back into this key, because its value vocabulary is not the field's: "wifi=wired"
  // is nonsense, and data/replaced_tags.txt rewrites "wifi=yes|free|no" into "internet_access" before
  // the generator sees the object. A value matched here is migrated instead - written to the field's
  // first key, with this key removed - which is the one place where OM touches a tag other than the
  // one it edited.
  bool m_migrateOnWrite = false;
};

struct FieldPolicy
{
  // Raw OSM value -> MWM value, for the whole tag value. See Identity above for the fields the
  // generator stores verbatim.
  Canonicalizer m_canonicalize = &Identity;

  // Raw token -> canonical token, for a field whose OSM value is a set of independent values. Null
  // means the value is one indivisible unit: it is matched and replaced whole. An empty result means
  // OM cannot represent the token, so it never matches anything the user saw and is therefore never
  // removed.
  Canonicalizer m_canonicalizeToken = nullptr;

  // What the raw value's tokens are separated by. Must be what the field's canonicalizer splits on,
  // or a token it sees would not be a token here and could not be taken away.
  char const * m_tokenSeparators = kTokenSeparators;

  // The field's values add up, so a value that is already there and was never shown to the user - it
  // appeared after the map snapshot, or OM cannot read it - is joined rather than replaced: a place
  // really can serve several cuisines. Where the field states one fact instead, a phone number or an
  // email address, a second value is a third-party conflict and the edit is refused.
  bool m_additive = false;

  // Every OSM key that can hold this field. OM edits whichever of them holds the value the user saw
  // and leaves the rest alone; the first entry is used only to create the tag when the field is
  // absent from the object entirely. Empty means the field lives in the journal key only. Which keys
  // can hold a field is fixed by what folds them on import (the metadata reader, or the generator for
  // the addr:* groups).
  std::span<FieldAlias const> m_aliases;

  // The MWM value is not what one OSM tag holds - a composed housenumber, a street name taken from
  // OM's street matching, a validator gated on the feature type. There is nothing to match an edit
  // against, so the writer falls back to the journal key or the sole existing alias.
  bool m_noCanonicalForm = false;

  // A raw value that explicitly negates a field the map represents only as present or absent.
  std::string_view m_negativeValue;

  Comparator m_equivalent = nullptr;
};

// These aliases come from the generator (osm2type.cpp), not from Metadata::TypeFromString, which
// folds none of them.
FieldAlias constexpr kStreetAliases[] = {{"addr:street"}, {"contact:street"}};
FieldAlias constexpr kHouseNumberAliases[] = {{"addr:housenumber"}, {"contact:housenumber"}};
FieldAlias constexpr kPostcodeAliases[] = {{"addr:postcode"}, {"contact:postcode"}, {"postal_code"}};

FieldAlias constexpr kPhoneAliases[] = {{"phone"}, {"contact:phone"}, {"contact:mobile"}, {"mobile"}};
FieldAlias constexpr kFaxAliases[] = {{"fax"}, {"contact:fax"}};
FieldAlias constexpr kEmailAliases[] = {{"email"}, {"contact:email"}};
FieldAlias constexpr kWebsiteAliases[] = {{"website"}, {"contact:website"}, {"url"}};
FieldAlias constexpr kFacebookAliases[] = {{"contact:facebook"}, {"facebook"}};
FieldAlias constexpr kInstagramAliases[] = {{"contact:instagram"}, {"instagram"}};
FieldAlias constexpr kTwitterAliases[] = {{"contact:twitter"}, {"twitter"}};
FieldAlias constexpr kVkAliases[] = {{"contact:vk"}, {"vk"}};
FieldAlias constexpr kInternetAliases[] = {{"internet_access"}, {"wifi", &CanonicalizeWifi, true}};

// The generator composes a housenumber from these (osm2type.cpp): with both a conscription (or
// provisional) number and a street number present it overrides an addr:housenumber that holds no
// '/', and with only one of them present it fills an empty addr:housenumber. They are components of
// the value, not spellings of it, so they must never be aliases: reading one as the housenumber
// would show half an address, and deleting one on write would corrupt it. What OM does write is the
// composition it can invert, see ClassifyHouseNumberWrite().
std::string_view constexpr kConscriptionNumberKey = "addr:conscriptionnumber";
std::string_view constexpr kProvisionalNumberKey = "addr:provisionalnumber";
std::string_view constexpr kStreetNumberKey = "addr:streetnumber";

struct FieldEntry
{
  std::string_view m_key;
  FieldPolicy m_policy;
};

// Every editable field needs an entry, including the ones stored verbatim - see Identity above and
// the completeness test in editor_tests. A field that is not editable has no entry and falls back to
// the identity policy: its value is compared and written under the key that names it.
FieldEntry constexpr kFieldPolicies[] = {
    // Names. "name:<lang>" is resolved by prefix, see FindFieldPolicy().
    {"name", {}},
    {"int_name", {}},
    {"alt_name", {}},
    {"old_name", {}},

    // Address.
    //
    // A housenumber is composed on import, so the MWM value "123/45" can be held by no tag at all -
    // no canonical form. See kConscriptionNumberKey for the components and ClassifyHouseNumberWrite()
    // for how a write is split back into them, or refused where it cannot be.
    {kHouseNumberKey, {.m_aliases = kHouseNumberAliases, .m_noCanonicalForm = true}},
    // A street name does not come from the tag at all: it is the default name of the street feature
    // the object was matched to (ReverseGeocoder::GetFeatureStreetName), which exists even when the
    // object carries no addr:street and can differ from the tag text.
    {"addr:street", {.m_aliases = kStreetAliases, .m_noCanonicalForm = true}},
    // "postal_code" means more than an address postcode elsewhere in OSM, but not on anything OM can
    // edit: every type that offers a postcode field is address-bearing, no boundary, place or highway
    // type is among them, and settlements are disabled in data/editor.config outright.
    {"addr:postcode", {.m_aliases = kPostcodeAliases}},
    {"addr:flats", {}},

    {"opening_hours", {.m_equivalent = &OpeningHoursEquivalent}},

    // OSM lists several numbers or addresses in one tag, separated by ';', and each of them is a
    // value in its own right: the editor changes the one the user changed and leaves the rest alone.
    // Not additive, though: the user filling in a phone number meant this is the number, so a second
    // one that appeared meanwhile is a conflict rather than something to co-list.
    {"phone", {.m_canonicalizeToken = &Identity, .m_aliases = kPhoneAliases}},
    // Not editable today (data/editor.config marks it editable="no"), listed for parity with phone.
    {"fax", {.m_canonicalizeToken = &Identity, .m_aliases = kFaxAliases}},
    {"email", {.m_canonicalizeToken = &Identity, .m_aliases = kEmailAliases}},

    {"denomination", {.m_canonicalize = &CanonicalizeDenomination}},
    // The generator's validator for these two is gated on the feature type (osm2meta.cpp), so there
    // is no canonical form a pure function can produce.
    {"operator", {.m_noCanonicalForm = true}},
    {"ele", {.m_noCanonicalForm = true}},
    // The generator rewrites a Wikipedia URL into "lang:Title", but the field is not editable
    // (data/editor.config keeps it commented out) so it cannot appear in a journal. If it becomes
    // editable, move ValidateAndFormat_wikipedia into indexer/osm_value_format.hpp and use it here.
    {"wikipedia", {}},

    {"website", {.m_canonicalize = &osm::ValidateAndFormat_url, .m_aliases = kWebsiteAliases}},
    {"website:menu", {.m_canonicalize = &osm::ValidateAndFormat_url}},

    {"contact:facebook",
     {.m_canonicalize = &FormatReadOnly<osm::ValidateAndFormat_facebook>, .m_aliases = kFacebookAliases}},
    {"contact:instagram",
     {.m_canonicalize = &FormatReadOnly<osm::ValidateAndFormat_instagram>, .m_aliases = kInstagramAliases}},
    {"contact:twitter",
     {.m_canonicalize = &FormatReadOnly<osm::ValidateAndFormat_twitter>, .m_aliases = kTwitterAliases}},
    {"contact:vk", {.m_canonicalize = &FormatReadOnly<osm::ValidateAndFormat_vk>, .m_aliases = kVkAliases}},
    {"contact:line", {.m_canonicalize = &FormatReadOnly<osm::ValidateAndFormat_contactLine>}},

    // The generator drops a multi-value outright, so the whole-value canonicalizer stays a whitelist
    // of single values and the map shows nothing for "internet_access=terminal;wlan". The tag still
    // legally holds a list, so the writer adds to it rather than overwriting claims OM cannot read.
    {"internet_access",
     {.m_canonicalize = &osm::ValidateAndFormat_internet,
      .m_canonicalizeToken = &osm::ValidateAndFormat_internet,
      .m_additive = true,
      .m_aliases = kInternetAliases}},

    {"stars", {.m_canonicalize = &FormatReadOnly<osm::ValidateAndFormat_stars>}},
    {"height", {.m_canonicalize = &FormatReadOnly<osm::ValidateAndFormat_height>}},
    {"building:levels", {.m_canonicalize = &osm::ValidateAndFormat_building_levels}},
    // A level holds "1;2" or "3-5", but the user edits it as one string and the generator normalizes
    // it as one string, so it is not a set of independent values.
    {"level", {.m_canonicalize = &osm::ValidateAndFormat_level}},
    {"drive_through", {.m_canonicalize = &osm::ValidateAndFormat_drive_through}},
    {"self_service", {.m_canonicalize = &osm::ValidateAndFormat_self_service}},
    {"outdoor_seating", {.m_canonicalize = &osm::ValidateAndFormat_outdoor_seating}},

    {kCuisineKey,
     {.m_canonicalize = &FormatReadOnly<CanonicalizeCuisines>,
      .m_canonicalizeToken = &FormatReadOnly<osm::NormalizeCuisineToken>,
      .m_tokenSeparators = kCuisineTokenSeparators,
      .m_additive = true}},
    // Derived from the vegetarian/vegan cuisine types, so the value is "yes" or nothing.
    {"diet:vegetarian", {.m_canonicalize = &CanonicalizeDiet, .m_negativeValue = "no"}},
    {"diet:vegan", {.m_canonicalize = &CanonicalizeDiet, .m_negativeValue = "no"}},
};

FieldPolicy const * FindFieldPolicy(std::string_view journalKey)
{
  if (journalKey.starts_with(kLocalNamePrefix))
    journalKey = "name";

  for (auto const & entry : kFieldPolicies)
    if (entry.m_key == journalKey)
      return &entry.m_policy;

  return nullptr;
}

FieldPolicy const & GetFieldPolicy(std::string_view journalKey)
{
  static FieldPolicy const kDefault{};
  auto const * policy = FindFieldPolicy(journalKey);
  return policy ? *policy : kDefault;
}

std::vector<std::string_view> SplitAndTrim(FieldPolicy const & policy, std::string_view value)
{
  std::vector<std::string_view> tokens;
  for (std::string_view token : strings::Tokenize(value, policy.m_tokenSeparators))
  {
    strings::Trim(token);
    if (!token.empty())
      tokens.push_back(token);
  }
  return tokens;
}

bool EquivalentCanonicalValues(FieldPolicy const & policy, std::string_view a, std::string_view b)
{
  if (a.empty() || b.empty())
    return false;
  if (a == b)
    return true;
  if (policy.m_equivalent)
    return policy.m_equivalent(a, b);
  if (!policy.m_canonicalizeToken)
    return false;

  auto tokensA = SplitAndTrim(policy, a);
  auto tokensB = SplitAndTrim(policy, b);
  base::SortUnique(tokensA);
  base::SortUnique(tokensB);
  return tokensA == tokensB;
}

/// @returns the canonical form of one token, or the token itself where OM has no vocabulary for it.
/// An unrepresentable token is never equal to a value the user saw, so it is never taken away, and it
/// is still recognized as a duplicate of itself.
std::string TokenKey(FieldPolicy const & policy, std::string_view token)
{
  ASSERT(policy.m_canonicalizeToken, ("Only a field whose value is a set of values has tokens."));

  auto key = policy.m_canonicalizeToken(std::string{token});
  return key.empty() ? std::string{token} : key;
}

std::vector<std::string> TokenKeys(FieldPolicy const & policy, std::string_view value)
{
  std::vector<std::string> keys;
  for (auto const token : SplitAndTrim(policy, value))
    keys.push_back(TokenKey(policy, token));
  return keys;
}

/// @returns @a raw with the tokens the user took away removed and the ones they added appended. The
/// journal has no per-token entries, so the delta is derived: what @a base holds and @a newValue does
/// not is gone, what @a newValue holds and @a base does not is new. A token nobody touched keeps its
/// place and its spelling, and a token OM cannot represent is in neither set, so it survives both
/// directions. A replaced token loses its position, which is preferable to guessing which addition
/// belongs to which removal.
std::string ApplyTokenDelta(FieldPolicy const & policy, std::string_view raw, std::string_view base,
                            std::string_view newValue)
{
  auto const baseTokens = TokenKeys(policy, base);
  auto const newTokens = TokenKeys(policy, newValue);

  std::vector<std::string> out;
  std::vector<std::string> present;
  for (auto const token : SplitAndTrim(policy, raw))
  {
    auto key = TokenKey(policy, token);
    if (base::IsExist(baseTokens, key) && !base::IsExist(newTokens, key))
      continue;

    out.emplace_back(token);
    present.push_back(std::move(key));
  }

  for (auto const token : SplitAndTrim(policy, newValue))
  {
    auto key = TokenKey(policy, token);
    if (base::IsExist(baseTokens, key) || base::IsExist(present, key))
      continue;

    out.emplace_back(token);
    present.push_back(std::move(key));
  }

  // ';' is what every multi-valued OSM tag is read with, so a value that also allows ',' is written
  // back with the one separator both sides agree on.
  return strings::JoinStrings(out, kTokenSeparators);
}

/// Writes @a value into @a key, or removes the tag when @a value is empty.
/// @returns true if the feature changed - a write that changes nothing is not a write, which is what
/// makes a replay of an already uploaded edit report NothingToDo.
bool WriteTag(XMLFeature & feature, std::string_view key, std::string_view value)
{
  strings::Trim(value);  // XMLFeature::SetTagValue trims as well, so compare what would be stored.

  if (value.empty())
  {
    if (!feature.HasTag(key))
      return false;

    feature.RemoveTag(key);
    return true;
  }

  if (feature.HasTag(key) && feature.GetTagValue(key) == value)
    return false;

  feature.SetTagValue(key, value);
  return true;
}

FieldWriteResult ApplyNorwegianNameEdit(XMLFeature & feature, std::string_view base, std::string_view newValue)
{
  std::string_view constexpr kNorwegianName = "name:no";
  std::string_view constexpr kBokmalName = "name:nb";
  auto const key = feature.GetTagValue(kBokmalName).empty() ? kNorwegianName : kBokmalName;
  std::string serverValue(feature.GetTagValue(key));
  if (serverValue == newValue)
    return {FieldWriteStatus::NothingToDo, std::move(serverValue)};
  if (serverValue != base)
    return {FieldWriteStatus::Unrepresentable, std::move(serverValue)};

  // Both spellings feed one name slot. Clearing it removes the fallback as well.
  if (newValue.empty())
  {
    feature.RemoveTag(kBokmalName);
    feature.RemoveTag(kNorwegianName);
  }
  else
  {
    WriteTag(feature, key, newValue);
  }
  return {FieldWriteStatus::Written, std::move(serverValue)};
}

struct FieldSource
{
  FieldAlias const & m_alias;
  std::string m_raw;
  std::string m_canonical;
};

std::vector<FieldSource> ReadSources(XMLFeature const & feature, FieldPolicy const & policy,
                                     std::span<FieldAlias const> aliases)
{
  std::vector<FieldSource> sources;
  for (auto const & alias : aliases)
  {
    if (feature.HasTag(alias.m_key))
    {
      auto raw = feature.GetTagValue(alias.m_key);
      auto const canonicalize = alias.m_canonicalize ? alias.m_canonicalize : policy.m_canonicalize;
      auto canonical = canonicalize(raw);
      sources.push_back({alias, std::move(raw), std::move(canonical)});
    }
  }
  return sources;
}

std::string_view FirstStatedValue(std::vector<FieldSource> const & sources)
{
  for (auto const & source : sources)
    if (!source.m_canonical.empty())
      return source.m_canonical;
  return {};
}

// What the generator's housenumber composition does to a write, for an object that carries the
// components it composes from.
struct HouseNumberWrite
{
  enum class Action
  {
    Write,
    Refuse,
    NothingToDo,
  };
  Action m_action = Action::Write;
  // The halves the new value is split back into, empty unless the object states both components.
  std::string_view m_conscriptionNumber;
  std::string_view m_streetNumber;
};

/// Decides how @a newValue can be written as the housenumber of @a feature, given what the generator
/// composes (osm2type.cpp): with both a conscription (or provisional) number and a street number
/// present it overrides an addr:housenumber that holds no '/', and with one of them present it fills
/// an empty one.
///
/// The components exist on the object or they do not. Where they do not, "addr:housenumber" is an
/// ordinary literal value whatever it looks like - "2/2" and "2/a" are house numbers in their own
/// right in Russia and elsewhere - and OM must never invent a component tag for it. Where they do,
/// the MWM value is the composition, so the only value OM can write is one that splits back into the
/// same two components, which are then updated with it; anything the composition would override or
/// refill is refused instead of being silently reverted on the next import.
///
/// "addr:provisionalnumber" holds a conscription number that has not been assigned yet. OM neither
/// invents nor changes one, and writing "addr:conscriptionnumber" next to it would leave the two
/// racing for the same half of the value, so such an object is refused.
HouseNumberWrite ClassifyHouseNumberWrite(XMLFeature const & feature, std::string_view base, std::string_view newValue)
{
  using Action = HouseNumberWrite::Action;
  auto const provisionalNumber = feature.GetTagValue(kProvisionalNumberKey);
  auto const conscriptionNumber = feature.GetTagValue(kConscriptionNumberKey);
  auto const streetNumber = feature.GetTagValue(kStreetNumberKey);
  bool const hasConscriptionNumber = !conscriptionNumber.empty() || !provisionalNumber.empty();
  bool const hasStreetNumber = !streetNumber.empty();

  if (!hasConscriptionNumber && !hasStreetNumber)
    return {};

  if (!hasConscriptionNumber || !hasStreetNumber)
  {
    // One component fills an empty housenumber, so a cleared value comes straight back. The value
    // itself is not composed, so everything else is an ordinary write, and the lone component is not
    // OM's to complete.
    return {.m_action = newValue.empty() ? Action::Refuse : Action::Write};
  }

  auto rawNumber = feature.GetTagValue(kHouseNumberKey);
  if (rawNumber.empty())
    rawNumber = feature.GetTagValue("contact:housenumber");
  auto const composed = (provisionalNumber.empty() ? conscriptionNumber : provisionalNumber) + "/" + streetNumber;

  auto const slash = newValue.find('/');
  if (rawNumber.find('/') != std::string::npos && rawNumber != composed)
  {
    if (newValue == rawNumber)
      return {.m_action = Action::NothingToDo};
    return {.m_action = base == rawNumber && slash != std::string_view::npos ? Action::Write : Action::Refuse};
  }

  if (!provisionalNumber.empty())
    return {.m_action = Action::Refuse};

  if (newValue == composed)
    return {.m_action = Action::NothingToDo};

  if (base != composed || slash == std::string_view::npos || newValue.find('/', slash + 1) != std::string_view::npos)
    return {.m_action = Action::Refuse};

  auto newConscriptionNumber = newValue.substr(0, slash);
  auto newStreetNumber = newValue.substr(slash + 1);
  strings::Trim(newConscriptionNumber);
  strings::Trim(newStreetNumber);
  if (newConscriptionNumber.empty() || newStreetNumber.empty())
    return {.m_action = Action::Refuse};

  return {.m_conscriptionNumber = newConscriptionNumber, .m_streetNumber = newStreetNumber};
}
}  // namespace

std::string Canonicalize(std::string_view journalKey, std::string_view rawValue)
{
  return GetFieldPolicy(journalKey).m_canonicalize(std::string{rawValue});
}

bool ValuesEquivalent(std::string_view journalKey, std::string_view a, std::string_view b)
{
  auto const & policy = GetFieldPolicy(journalKey);
  return a == b || EquivalentCanonicalValues(policy, policy.m_canonicalize(std::string{a}),
                                             policy.m_canonicalize(std::string{b}));
}

bool HasFieldPolicy(std::string_view journalKey)
{
  return FindFieldPolicy(journalKey) != nullptr;
}

FieldWriteResult ApplyFieldEdit(XMLFeature & feature, std::string_view journalKey, std::string_view base,
                                std::string_view newValue, bool hasOriginal)
{
  ASSERT(!journalKey.empty(), ());

  if (journalKey == "name:no")
    return ApplyNorwegianNameEdit(feature, base, newValue);

  auto const & policy = GetFieldPolicy(journalKey);
  // Every OSM key that can hold this field; the first one is where the tag is created if none does.
  FieldAlias const journalKeyAlias{journalKey};
  std::span<FieldAlias const> aliases{&journalKeyAlias, 1};
  if (!policy.m_aliases.empty())
  {
    ASSERT_EQUAL(policy.m_aliases.front().m_key, journalKey, ("The journal names a field by the key OM creates."));
    aliases = policy.m_aliases;
  }

  auto const sources = ReadSources(feature, policy, aliases);
  auto const serverValue = FirstStatedValue(sources);

  // A housenumber the object composes from tags of its own is written as those tags too, or refused
  // where the composition would take the write back. This is a fact read off the generator, not
  // doubt, so it overrules the fallback below.
  HouseNumberWrite composition;
  if (journalKey == kHouseNumberKey)
  {
    composition = ClassifyHouseNumberWrite(feature, base, newValue);
    switch (composition.m_action)
    {
    case HouseNumberWrite::Action::Write: break;
    case HouseNumberWrite::Action::Refuse: return {FieldWriteStatus::Unrepresentable, std::string{serverValue}};
    case HouseNumberWrite::Action::NothingToDo: return {FieldWriteStatus::NothingToDo, std::string{newValue}};
    }
  }

  // The components are written with the value they were split from: leaving them behind would keep
  // the object stating the old address, and the composition would put it back as soon as the new
  // housenumber lost its '/'.
  auto const writeComponents = [&feature, &composition]
  {
    if (composition.m_conscriptionNumber.empty())
      return false;

    ASSERT(feature.HasTag(kConscriptionNumberKey) && feature.HasTag(kStreetNumberKey),
           ("A component is only ever updated, never invented: an object without them holds a plain "
            "housenumber, whatever it looks like."));

    bool changed = WriteTag(feature, kConscriptionNumberKey, composition.m_conscriptionNumber);
    changed |= WriteTag(feature, kStreetNumberKey, composition.m_streetNumber);
    return changed;
  };

  // Turns "the feature changed" into the field's verdict. A clear that another alias survives is not
  // a plain success: OM took away what the map showed the user, and the next import shows what is
  // left, so the caller can tell them the field did not go away.
  auto const finish = [&](bool changed) -> FieldWriteResult
  {
    if (!changed)
      return {FieldWriteStatus::NothingToDo, std::string{serverValue}};

    if (newValue.empty())
    {
      auto const remaining = ReadSources(feature, policy, aliases);
      if (auto stated = FirstStatedValue(remaining); !stated.empty())
        return {FieldWriteStatus::ClearedButStillStated, std::string{stated}};
    }

    return {FieldWriteStatus::Written, std::string{serverValue}};
  };

  auto const canonicalBase = policy.m_canonicalize(std::string{base});
  auto const canonicalNew = policy.m_canonicalize(std::string{newValue});
  auto const matchesValue = [&](FieldSource const & source, std::string_view value, std::string_view canonical)
  {
    // The first journal entry can come from an imported MWM, such as a height rounded to "0",
    // or from the editor after a previous upload, such as a website ending in '/'.
    return (!source.m_alias.m_canonicalize && source.m_raw == value) ||
           EquivalentCanonicalValues(policy, source.m_canonical, value) ||
           (value != canonical && EquivalentCanonicalValues(policy, source.m_canonical, canonical));
  };
  auto const hasNewValue = [&](FieldSource const & source) { return matchesValue(source, newValue, canonicalNew); };

  // Match the edited source before recognizing a replay. An unrelated alias may already have the
  // new value while the tag the user saw still holds the old one.
  std::vector<FieldSource const *> matched;
  for (auto const & source : sources)
    if (base.empty() ? !policy.m_negativeValue.empty() && source.m_raw == policy.m_negativeValue
                     : matchesValue(source, base, canonicalBase))
      matched.push_back(&source);

  if (matched.empty())
  {
    if ((newValue.empty() && sources.empty()) || (!newValue.empty() && std::ranges::any_of(sources, hasNewValue)))
      return finish(false);

    if (sources.empty() && base.empty())
    {
      bool changed = WriteTag(feature, aliases.front().m_key, newValue);
      changed |= writeComponents();
      return finish(changed);
    }

    // Something holds the field and the map did not show it: OM cannot read it, or it appeared after
    // the user's map snapshot. Where the field's values add up, a token joins the claims instead of
    // overwriting one that was never seen; where it states one fact, the two claims are a conflict.
    if (base.empty() && policy.m_additive && !sources.front().m_alias.m_migrateOnWrite)
    {
      auto const & source = sources.front();
      if (journalKey == "internet_access")
      {
        // A denial cannot be joined to a list of access methods. Apply a denial to a list that
        // import did not show, or treat a newer, explicit denial as a conflict.
        if (canonicalNew == "no" && source.m_canonical.empty())
          return finish(WriteTag(feature, source.m_alias.m_key, newValue));
        if (canonicalNew == "no" || base::IsExist(TokenKeys(policy, source.m_raw), "no"))
          return {FieldWriteStatus::Unrepresentable, std::string{serverValue}};
      }
      return finish(WriteTag(feature, source.m_alias.m_key, ApplyTokenDelta(policy, source.m_raw, base, newValue)));
    }

    // A derived value may differ from every tag. Update the sole alias where it exists, or use the
    // journal key when the field has no tag or already has a primary tag.
    if (policy.m_noCanonicalForm && (hasOriginal || sources.empty()))
    {
      bool changed = WriteTag(feature, sources.size() == 1 ? sources.front().m_alias.m_key : journalKey, newValue);
      changed |= writeComponents();
      return finish(changed);
    }

    // Distinguish aliases with incompatible values from a single newer value in the upload error.
    for (auto const & source : sources)
      if (!source.m_canonical.empty() && !EquivalentCanonicalValues(policy, source.m_canonical, serverValue))
        return {FieldWriteStatus::Ambiguous, {}};

    return {FieldWriteStatus::Unrepresentable, std::string{serverValue}};
  }

  auto const * primary = sources.front().m_alias.m_key == journalKey ? &sources.front() : nullptr;
  if (!newValue.empty() && primary && !base::IsExist(matched, primary) && !hasNewValue(*primary) &&
      std::ranges::any_of(matched, [](auto const * source) { return source->m_alias.m_migrateOnWrite; }))
    return {FieldWriteStatus::Unrepresentable, std::string{serverValue}};

  // Every matching source holds exactly the value the user was editing, so the same delta applies to
  // each of them. Updating only one would leave a stale copy that can win the next import race.
  bool changed = writeComponents();
  for (auto const * source : matched)
  {
    if (!newValue.empty() && hasNewValue(*source))
      continue;

    if (source->m_alias.m_migrateOnWrite)
    {
      changed |= WriteTag(feature, source->m_alias.m_key, {});
      if (!newValue.empty() && (!primary || !hasNewValue(*primary)))
        changed |= WriteTag(feature, journalKey, newValue);
      continue;
    }

    auto const out =
        policy.m_canonicalizeToken ? ApplyTokenDelta(policy, source->m_raw, base, newValue) : std::string{newValue};
    changed |= WriteTag(feature, source->m_alias.m_key, out);
  }

  return finish(changed);
}

std::string DebugPrint(FieldWriteStatus status)
{
  switch (status)
  {
  case FieldWriteStatus::Written: return "Written";
  case FieldWriteStatus::NothingToDo: return "NothingToDo";
  case FieldWriteStatus::ClearedButStillStated: return "ClearedButStillStated";
  case FieldWriteStatus::Ambiguous: return "Ambiguous";
  case FieldWriteStatus::Unrepresentable: return "Unrepresentable";
  }
  UNREACHABLE();
}
}  // namespace editor
