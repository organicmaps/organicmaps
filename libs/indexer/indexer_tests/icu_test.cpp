#include "testing/testing.hpp"

#include "indexer/transliteration_loader.hpp"

#include "platform/localization.hpp"
#include "platform/platform.hpp"
#include "platform/platform_tests_support/scoped_dir.hpp"
#include "platform/preferred_languages.hpp"

#include "coding/file_reader.hpp"
#include "coding/file_writer.hpp"
#include "coding/zip_creator.hpp"
#include "coding/zip_reader.hpp"

#include "base/file_name_utils.hpp"

#include <unicode/utypes.h>

#include <algorithm>
#include <string>

namespace icu_test
{
UNIT_TEST(ICU_Collation)
{
  InitTransliterationInstanceWithDefaultDirs();

  // The bundled archive must include both Chinese orderings.
  TEST(platform::StringCollator("zh")("北京", "上海"), ("Pinyin"));
  TEST(platform::StringCollator("zh-Hant")("天津", "北京"), ("Stroke count"));
}

UNIT_TEST(ICU_SortedLanguages)
{
  InitTransliterationInstanceWithDefaultDirs();

  using Lang = StringUtf8Multilang::Lang;
  for (bool const includeServiceLangs : {false, true})
  {
    auto const langs = languages::GetSortedLanguages(includeServiceLangs, "cs-CZ");
    auto const & supported = StringUtf8Multilang::GetSupportedLanguages(includeServiceLangs);
    TEST(std::ranges::is_permutation(langs, supported, {}, &Lang::m_code, &Lang::m_code), ());

    // Czech treats Č as a separate letter after C. Compare the codes of the displayed rows.
    auto const find = [&](auto code) { return std::ranges::find(langs, code, &Lang::m_code); };
    TEST(find("cy") < find("cs") && find("cs") < find("da"), ("Cymraeg, Čeština, Dansk"));
  }

  auto const english = languages::GetSortedLanguages(false /* includeServiceLangs */, "en-US");
  TEST(std::ranges::find(english, "cs", &Lang::m_code) < std::ranges::find(english, "cy", &Lang::m_code), ());
}

UNIT_TEST(ICU_ApkDataUpdates)
{
  char constexpr kAsset[] = "assets/" U_ICUDATA_NAME ".dat";
  auto const dir = GetPlatform().WritablePathForFile("icu_cache_test");
  platform::tests_support::ScopedDirCleanup const cleanup(dir);
  auto const apk = base::JoinPath(dir, "base.apk");
  auto const writeApk = [&](std::string const & data)
  {
    auto const source = base::JoinPath(dir, "source");
    FileWriter(source).Write(data.data(), data.size());
    TEST(CreateZipFromFiles({source}, {kAsset}, apk), ());
  };
  auto const checkData = [&](std::string const & expected)
  {
    auto const path = base::JoinPath(PrepareICUDataFromApk(apk, dir), U_ICUDATA_NAME ".dat");
    TEST(Platform::IsFileExistsByFullPath(path), (path, expected));
    std::string contents;
    FileReader(path).ReadAsString(contents);
    TEST_EQUAL(contents, expected, (path));
    return path;
  };

  auto const legacy = base::JoinPath(dir, "icudt78l.dat");
  FileWriter(legacy).Write("old", 3);
  writeApk("first");
  auto const cached = checkData("first");
  TEST(!Platform::IsFileExistsByFullPath(legacy), ());

  FileWriter(cached).Write("fi", 2);
  checkData("first");

  // Block the temporary output so the APK opens but extraction fails.
  writeApk("other");  // Same size, different contents.
  auto const crc = ZipFileReader(apk, kAsset).Crc32();
  auto const tmp = base::JoinPath(dir, U_ICUDATA_NAME ".dat." + std::to_string(crc), U_ICUDATA_NAME ".dat.tmp");
  TEST(Platform::MkDirRecursively(tmp), ());
  checkData("first");

  TEST(Platform::RmDir(tmp) == Platform::ERR_OK, (tmp));
  checkData("other");
  TEST(!Platform::IsFileExistsByFullPath(cached), ());
}
}  // namespace icu_test
