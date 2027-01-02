#include "testing/testing.hpp"

#include "base/internal/message.hpp"
#include "base/scope_guard.hpp"

#include "std/target_os.hpp"

#include <chrono>
#include <clocale>
#include <ctime>
#include <string>
#include <string_view>

UNIT_TEST(DebugPrint_Char)
{
  char const * s = "Тест";

  char const arr1[] = "Тест";
  char constexpr arr2[] = "Тест";
  char arr3[] = "Тест";

  std::string str(s);
  char * s2 = str.data();

  TEST_EQUAL(s, DebugPrint(s), ());
  TEST_EQUAL(s, DebugPrint(arr1), ());
  TEST_EQUAL(s, DebugPrint(arr2), ());
  TEST_EQUAL(s, DebugPrint(arr3), ());
  TEST_EQUAL(s, DebugPrint(s2), ());
  TEST_EQUAL(s, DebugPrint(str), ());
}

UNIT_TEST(DebugPrint_StringView)
{
  std::string_view const slice("a\0bc", 3);
  TEST_EQUAL(DebugPrint(slice), std::string("a\0b", 3), ());
  TEST_EQUAL(base::Message("value", slice), std::string("value a\0b", 9), ());
  TEST_EQUAL(DebugPrint(std::string_view{}), "", ());
}

UNIT_TEST(DebugPrint_TimePoint)
{
  // The names are in English with any LC_TIME. Some systems don't have this locale: the "C" one stays then.
  std::string const oldLocale = std::setlocale(LC_TIME, nullptr);
  SCOPE_GUARD(restoreLocale, [&oldLocale] { std::setlocale(LC_TIME, oldLocale.c_str()); });
  std::setlocale(LC_TIME, "fr_FR.UTF-8");

  // Noon of a local day, so the text is the same in all time zones. A day of one digit gets a space.
  std::tm tm{};
  tm.tm_year = 2026 - 1900;
  tm.tm_mon = 11;
  tm.tm_mday = 6;
  tm.tm_hour = 12;
  tm.tm_min = 34;
  tm.tm_sec = 56;
  tm.tm_isdst = -1;
  auto const time = std::chrono::system_clock::from_time_t(std::mktime(&tm));
  TEST_EQUAL(DebugPrint(time), "Sun Dec  6 12:34:56 2026", ());
}

#ifdef OMIM_OS_WINDOWS
UNIT_TEST(DebugPrint_TimePoint_Before1970)
{
  // The CRT gives no local time here.
  TEST_EQUAL(DebugPrint(std::chrono::system_clock::from_time_t(-86401)), "1969-12-30T23:59:59Z", ());
}
#endif
