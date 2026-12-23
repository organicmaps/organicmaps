#pragma once

#include <string>
#include <string_view>

namespace editor
{
class XMLFeature;

// Per-field knowledge about the OSM tags the editor writes: which keys can hold a field (its
// aliases), and how a raw OSM value maps into the MWM value domain.
//
// The editor's journal stores values as they appear in the MWM, which is not always what OSM holds:
// data/replaced_tags.txt rewrites whole tags, generator/osm2type.cpp normalizes and composes some of
// them, and generator/osm2meta.cpp strips a trailing slash from a website, turns "40'" into "12.2"
// and drops what it cannot parse. Comparing the two domains directly reports ordinary edits as
// third-party conflicts, so everything that has to compare them goes through Canonicalize() here.

/// Maps a raw OSM value of the field named by @a journalKey into the MWM value domain: the value the
/// map ends up showing. Returns an empty string for a value the map drops, and the raw value for a
/// key with no policy entry.
std::string Canonicalize(std::string_view journalKey, std::string_view rawValue);

/// True if two raw OSM values mean the same thing for this field. opening_hours is compared
/// semantically ("8:00" == "08:00"), a field whose value is a ';'-separated set (a phone list,
/// cuisines) as a set, so that a reordering is not a change, and every other field as canonicalized
/// strings.
bool ValuesEquivalent(std::string_view journalKey, std::string_view a, std::string_view b);

/// True if the field has an explicit policy entry. Every editable field must have one, otherwise
/// its values are compared in the wrong domain - see the completeness test in editor_tests.
bool HasFieldPolicy(std::string_view journalKey);

enum class FieldWriteStatus
{
  Written,      // a tag was added, changed or removed; the upload is worth sending
  NothingToDo,  // the object already says what the user asked for: a replay, or an absent field cleared
  // The field was cleared and another tag still holds a value for it - one OM never showed the user
  // and therefore must not delete. The write went through, but the field will not look cleared: the
  // value left behind is what the map shows on the next import.
  ClearedButStillStated,
  Ambiguous,        // the field's sources disagree and none of them holds the value the user saw
  Unrepresentable,  // no tag holds the value the user saw, the write would destroy something OM never
                    // showed, or the generator would compose the value back over it
};

struct FieldWriteResult
{
  FieldWriteStatus m_status = FieldWriteStatus::NothingToDo;
  /// Canonical server value for upload diagnostics. For ClearedButStillStated, this is the value
  /// remaining after the edit. For Ambiguous, a single server value is unavailable.
  std::string m_serverValue;
};

/// Applies one field edit to @a feature by changing the tag - or the token inside a tag - that holds
/// @a base, the value OM showed the user. Every other tag is left untouched: OM never moves a value
/// between alias keys. The upload migrates aliases with different value vocabularies, writes
/// composed housenumbers into their existing component tags, and clears both spellings of the
/// shared Norwegian name slot. An empty @a newValue clears the field, taking away what the user
/// saw and leaving whatever OM's canonical view does not represent. Writes nothing and reports
/// why when the source cannot be located, see FieldWriteStatus.
/// A creation journal has no original map value, so @a hasOriginal is false during its replay.
FieldWriteResult ApplyFieldEdit(XMLFeature & feature, std::string_view journalKey, std::string_view base,
                                std::string_view newValue, bool hasOriginal = true);

std::string DebugPrint(FieldWriteStatus status);
}  // namespace editor
