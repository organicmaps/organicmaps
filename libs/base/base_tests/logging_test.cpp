#include "testing/testing.hpp"

#include "base/logging.hpp"
#include "base/scope_guard.hpp"

#include <utility>
#include <vector>

UNIT_TEST(Logging_Level)
{
  base::ScopedLogLevelChanger const guard(LWARNING);
  int levels = 0;
  auto const level = [&](base::LogLevel value)
  {
    ++levels;
    return value;
  };
  int messages = 0;

  using Records = std::vector<std::pair<base::LogLevel, bool>>;
  static Records records;
  records.clear();
  {
    auto const previous =
        base::SetLogMessageFn([](base::LogLevel severity, base::SrcPoint const & src, std::string const &)
    { records.emplace_back(severity, src.Line() > 0); });
    SCOPE_GUARD(restoreLogger, [&] { base::SetLogMessageFn(previous); });

    LOG(level(LINFO), (++messages));
    LOG_SHORT(level(LINFO), (++messages));
    LOG(level(LWARNING), (++messages));
    LOG_SHORT(level(LWARNING), (++messages));
    LOG_FORCE(level(LINFO), (++messages));
  }
  bool const hasSource = SRC().Line() > 0;
  Records const expected = {{LWARNING, hasSource}, {LWARNING, false}, {LINFO, hasSource}};
  TEST_EQUAL(records, expected, ());
  TEST_EQUAL(levels, 5, ());
  TEST_EQUAL(messages, 3, ());
}

UNIT_TEST(NullMessage)
{
  char const * ptr = nullptr;
  TEST_EQUAL(base::Message("Null message test", ptr), "Null message test NULL string pointer", ());
}

UNIT_TEST(Logging_ConditionalLog)
{
  base::ScopedLogLevelChanger const guard(LWARNING);
  int conditions = 0;
  int messages = 0;
  CLOG(LWARNING, ++conditions == 1, (++messages));
  CLOG(LINFO, ++conditions == 0, (++messages));
  TEST_EQUAL(conditions, 2, ());
  TEST_EQUAL(messages, 0, ());

  CLOG(LWARNING, ++conditions == 0, (++messages));
  TEST_EQUAL(conditions, 3, ());
  TEST_EQUAL(messages, 1, ());
}
