#include "testing/testing.hpp"

#include "indexer/transliteration_loader.hpp"

#include <unicode/coll.h>
#include <unicode/locid.h>

#include <memory>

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
}  // namespace icu_test
