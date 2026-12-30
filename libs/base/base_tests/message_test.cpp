#include "testing/testing.hpp"

#include "base/internal/message.hpp"

#include <array>
#include <chrono>
#include <ctime>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

namespace message_test
{
enum class Status
{
  Ready
};

std::string_view DebugPrint(Status)
{
  return "ready";
}

UNIT_TEST(Message_CustomStringView)
{
  TEST_EQUAL(base::Message(Status::Ready), "ready", ());
  TEST_EQUAL(base::Message(Status::Ready, "", Status::Ready), "ready  ready", ());
  TEST_EQUAL(base::Message(std::string_view{}, Status::Ready, std::string{}), " ready ", ());
}

UNIT_TEST(Message_NestedContainers)
{
  std::vector<std::optional<std::array<int, 2>>> const values = {std::array{1, 2}, std::nullopt};
  TEST_EQUAL(base::Message(values), "[2: optional([2: 1 2 ]) nullopt ]", ());
  std::optional<std::deque<Status>> const queue = std::deque{Status::Ready};
  TEST_EQUAL(base::Message(queue), "optional([1: ready ])", ());
}

}  // namespace message_test

UNIT_TEST(Message_LocalTime)
{
  std::time_t const t = 1234567890;
  std::string expected = std::ctime(&t);
  expected.pop_back();
  TEST_EQUAL(base::Message(std::chrono::system_clock::from_time_t(t)), expected, ());
}
