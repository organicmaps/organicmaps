#include "testing/testing.hpp"

#include "base/internal/message.hpp"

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
