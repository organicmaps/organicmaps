#include "search-v2/multilang.hpp"

#include "indexer/feature_utils.hpp"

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
  return StringUtf8Multilang::kUnsupportedLanguageCode;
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
