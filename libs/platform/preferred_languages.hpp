#pragma once

#include "coding/string_utf8_multilang.hpp"

#include "base/buffer_vector.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace languages
{
/// @return List of original system languages in the form "en-US|ru-RU|es|zh-Hant".
std::string GetPreferred();

/// First preferred language at startup, e.g. "en-US" or "zh-Hant".
std::string GetCurrentOrig();

/// The Android app language can change without restarting the process.
std::string GetCurrentUiLocale();

/// Supported languages sorted by the displayed name in the given UI locale.
StringUtf8Multilang::Languages GetSortedLanguages(bool includeServiceLangs, std::string const & locale);

/// @return @a lang in our Twine translations compatible format, e.g. "en", "pt" or "zh-Hant".
/// Drops the region but keeps the Chinese script.
std::string GetTwine(std::string_view lang);

/// @return Current language in our Twine translations compatible format, e.g. "en", "pt" or "zh-Hant".
std::string GetCurrentTwine();
std::string GetCurrentMapTwine();

/// @return Primary language subtag, e.g. "en", "zh" or "nb".
/// Drops script and region subtags. Map-language aliases are resolved by StringUtf8Multilang.
std::string Normalize(std::string_view lang);
std::string GetCurrentNorm();
std::string GetCurrentMapLanguage();

/// @return The first of @a preferred languages the core supports, with its original script and
/// region kept (e.g. "zh-Hant", not "zh"), or the default language code if none is supported.
/// Normalize() it for a core language code, or GetTwine() it for a Twine locale.
std::string SelectMapLanguage(buffer_vector<std::string, 4> const & preferred);

/// Overrides OS language preferences during process startup. Must be called before any language getter.
void SetPreferredLanguageOverride(std::string_view language);

/// Script a Chinese language tag is written in.
enum class ChineseScript
{
  NotChinese,
  Simplified,
  Traditional,
};

/// @return Script of the Chinese locale @a tag, or NotChinese if its primary subtag is not "zh".
/// Case-insensitive and subtag-aware: region and script subtags are matched as whole segments, so
/// an Android regional preference like "zh-CN-u-fw-mon" (first day of week = Monday) stays
/// Simplified instead of matching Macau ("mo") inside "mon".
ChineseScript GetChineseScript(std::string_view tag);

std::string DebugPrint(ChineseScript script);

/// @return True if @a tag begins with @a prefix and @a prefix ends on a subtag boundary, so that
/// the three-letter "fil-PH" (Filipino) does not start with "fi" (Finnish). Case-sensitive, and
/// @a prefix must use the same subtag delimiters as @a tag: "en-US" is not a prefix of "en_US".
bool StartsWithSubtags(std::string_view tag, std::string_view prefix) noexcept;

buffer_vector<std::string, 4> const & GetSystemPreferred();

/// Locale-driven CJK font variant resolver. Owns the variant enum, locale/SFNT-family-name
/// /filename → variant mappings, and the cross-variant fallback chain (e.g. HK → TC → SC).
class CJKResolver
{
public:
  enum class Variant : uint8_t
  {
    JP,
    KR,
    SC,
    TC,
    HK,
  };

  /// Case-insensitive, primary-subtag aware. SC for non-CJK tags so callers always have a usable
  /// variant.
  static Variant FromLanguageTag(std::string_view tag);
  static std::optional<Variant> FromSfntFamilyName(std::string_view family) noexcept;
  static std::optional<Variant> FromFontFileName(std::string_view fileName) noexcept;

  /// True if the filename looks like a Pan-CJK font collection (e.g. NotoSansCJK-Regular.ttc),
  /// for which the consumer should pick a face index via the resolver instead of loading face 0.
  static bool IsCJKContainerFileName(std::string_view fileName) noexcept;

  /// Best-to-worst fallback chain (first = userVariant). Last-resort entries (e.g. KR for an HK
  /// user) keep some CJK rendering rather than .notdef boxes — a wrong-region glyph beats no glyph.
  static std::array<Variant, 5> FallbackChain(Variant userVariant) noexcept;

  CJKResolver();

  Variant User() const noexcept { return m_user; }
  std::array<Variant, 5> FallbackChain() const noexcept { return FallbackChain(m_user); }

private:
  Variant m_user;
};

std::string DebugPrint(CJKResolver::Variant v);
}  // namespace languages
