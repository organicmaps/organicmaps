#include "search-v2/multilang.hpp"

#include "indexer/feature_utils.hpp"

#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"

#include <string>

namespace search::v2::util
{
int8_t GetLangCode(std::string_view subtag)
{
  int8_t const code = StringUtf8Multilang::GetLangIndex(subtag);
  if (code != StringUtf8Multilang::kUnsupportedLanguageCode)
    return code;

  // Fold OSM subtag variants into the shared language table.
  std::pair<std::string_view, std::string_view> constexpr folds[] = {
      {"zh-Hans", "zh"},    {"zh-Hant", "zh"},    {"ja-Hira", "ja_kana"},
      {"ja-Latn", "ja_rm"}, {"ko-Latn", "ko_rm"}, {"zh-Latn-pinyin", "zh_pinyin"}};
  for (auto const & [source, target] : folds)
    if (subtag == source)
      return StringUtf8Multilang::GetLangIndex(target);

  // A locale of a device has more subtags, "en-US", "pt_BR", "zh_Hant_TW": the language is the first one, with its
  // script when the locale tells it. A script has 4 letters, and one without a slot is unknown: "sr-Latn".
  auto constexpr kDelimiters = "-_";
  size_t const langEnd = subtag.find_first_of(kDelimiters);
  if (langEnd == std::string_view::npos)
    return StringUtf8Multilang::kUnsupportedLanguageCode;
  auto const lang = subtag.substr(0, langEnd);
  auto const script = subtag.substr(langEnd + 1, subtag.find_first_of(kDelimiters, langEnd + 1) - langEnd - 1);
  if (script.size() != 4 || !base::AllOf(script, [](char c) { return strings::IsASCIILatin(c); }))
    return StringUtf8Multilang::GetLangIndex(lang);
  auto const variant = std::string(lang) + '-' + std::string(script);
  return variant == subtag ? StringUtf8Multilang::kUnsupportedLanguageCode : GetLangCode(variant);
}

std::string_view GetBestName(StringUtf8Multilang const & names, feature::RegionData const & regionData,
                             LangsBufferT const & priority)
{
  for (auto const lang : priority)
  {
    std::string_view name;
    if (names.GetString(lang, name) && !name.empty())
      return name;
  }

  auto fallbackLang = priority.empty() ? StringUtf8Multilang::kDefaultCode : priority.front();
  for (auto const lang : priority)
  {
    // A default name belongs to the MWM's languages, including the query's language.
    if (feature::NameParamsIn(names, regionData, lang, false /* allowTranslit */).IsNativeOrSimilarLang())
    {
      fallbackLang = lang;
      break;
    }
  }

  feature::NameParamsOut result;
  feature::GetReadableName({names, regionData, fallbackLang, false /* allowTranslit */}, result);
  if (!result.primary.empty())
    return result.primary;

  std::string_view first;
  names.ForEach([&](int8_t code, std::string_view name)
  {
    if (StringUtf8Multilang::IsAltOrOldName(code) || name.empty())
      return base::ControlFlow::Continue;
    first = name;
    return base::ControlFlow::Break;
  });
  return first;
}
}  // namespace search::v2::util
