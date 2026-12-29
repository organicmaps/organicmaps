#include "testing/testing.hpp"

#include "search/highlighting.hpp"

#include "base/string_utils.hpp"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace highlighting_tests
{
UNIT_TEST(SearchStringTokensIntersectionRange)
{
  using Ranges = std::vector<std::pair<uint16_t, uint16_t>>;
  auto const check =
      [](std::string const & title, std::initializer_list<std::string_view> query, Ranges const & expected)
  {
    std::vector<strings::UniString> tokens;
    for (auto const token : query)
      tokens.push_back(strings::MakeUniString(token));

    Ranges actual;
    search::SearchStringTokensIntersectionRanges(title, tokens.begin(), tokens.end(),
                                                 [&](auto range) { actual.push_back(range); });
    TEST_EQUAL(actual, expected, (title));
  };

  check("улица Карла Маркса", {"карла", "маркса"}, {{6, 5}, {12, 6}});
  check("ул. Карла Маркса", {"карла", "маркса"}, {{4, 5}, {10, 6}});
  check("Карлов Мост", {"карла", "маркса"}, {});
  check("улица Карбышева", {"ул", "кар"}, {{0, 2}, {6, 3}});
  check("Беларусь Минск Цирк", {"цирк", "минск"}, {{9, 5}, {15, 4}});

  check("улица Карла Маркса", {"ар"}, {});
  check("Карлов Мост", {"ар"}, {});
  check("улица Карла Маркса", {"карла", "м"}, {{6, 5}, {12, 1}});
  check("ул. Карла Маркса", {"карла", "м"}, {{4, 5}, {10, 1}});
  check("улица Карла Маркса", {"кар", "мар"}, {{6, 3}, {12, 3}});

  check("цирк", {"цирк", "минск"}, {{0, 4}});
  check("Беларусь, Цирк, Минск", {"минск", "цирк"}, {{10, 4}, {16, 5}});
  check("", {""}, {});
  check("", {"цирк", ""}, {});
  check("Беларусь, Цирк, Минск", {"цирк", ""}, {{10, 4}});

  check(".-карла, маркса", {"карла", "м"}, {{2, 5}, {9, 1}});
  check(".-карла маркса ", {"карла", "маркса"}, {{2, 5}, {8, 6}});
  check("улица Карла Маркса", {"ул", "кар"}, {{0, 2}, {6, 3}});
  check("улица Карла Либнехта", {"ул", "кар"}, {{0, 2}, {6, 3}});
  check("улица Максима Богдановича", {"ул", "бог"}, {{0, 2}, {14, 3}});

  // UTF-16 counts a supplementary character twice before or inside the match.
  check("🏠 Big Stone", {"big"}, {{3, 3}});
  check("𠮷野家", {"𠮷野"}, {{0, 3}});
  check("小𠮷", {"小"}, {{0, 1}});

  // Neither the start nor the length may wrap in a long imported title.
  std::string const longToken(65536, 'x');
  check(longToken + " Big", {"big"}, {});
  check(longToken, {longToken}, {});
}
}  // namespace highlighting_tests
