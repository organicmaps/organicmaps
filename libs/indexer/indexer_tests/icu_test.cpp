#include "testing/testing.hpp"

#include "indexer/transliteration_loader.hpp"

#include "platform/platform.hpp"
#include "platform/platform_tests_support/scoped_dir.hpp"

#include "coding/file_reader.hpp"
#include "coding/file_writer.hpp"
#include "coding/zip_creator.hpp"
#include "coding/zip_reader.hpp"

#include "base/file_name_utils.hpp"

#include <unicode/coll.h>
#include <unicode/locid.h>

#include <memory>
#include <string>

namespace icu_test
{
UNIT_TEST(ICU_Collation)
{
  InitTransliterationInstanceWithDefaultDirs();

  auto const checkOrder = [](char const * locale, char const * first, char const * second)
  {
    UErrorCode status = U_ZERO_ERROR;
    std::unique_ptr<icu::Collator> collator(icu::Collator::createInstance(icu::Locale(locale), status));
    TEST(U_SUCCESS(status), (locale, u_errorName(status)));
    collator->setAttribute(UCOL_NUMERIC_COLLATION, UCOL_ON, status);
    TEST_EQUAL(collator->compareUTF8(first, second, status), UCOL_LESS, (locale, first, second, u_errorName(status)));
  };

  checkOrder("pl-PL", "Day ٤", "Day 10");

  // Root collation reverses each of these pairs.
  checkOrder("pl-PL", "Lublin", "Łódź");
  checkOrder("zh", "北京", "上海");       // Pinyin.
  checkOrder("zh-Hant", "天津", "北京");  // Stroke count.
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
