#pragma once

#include "base/internal/message.hpp"
#include "base/src_point.hpp"
#include "base/thread.hpp"
#include "base/timer.hpp"

#include <array>
#include <atomic>
#include <map>
#include <optional>
#include <string>

namespace base
{
enum LogLevel
{
  LDEBUG,
  LINFO,
  LWARNING,
  LERROR,
  LCRITICAL,

  NUM_LOG_LEVELS
};

class LogHelper
{
public:
  static LogHelper & Instance();

  int GetThreadID();
  void WriteProlog(std::ostream & s, LogLevel level);
  static void WriteLog(std::ostream & s, SrcPoint const & srcPoint, std::string const & msg);

private:
  int m_threadsCount{0};
  std::map<threads::ThreadID, int> m_threadID;

  Timer m_timer;
};

std::string ToString(LogLevel level);
std::optional<LogLevel> FromString(std::string const & s);
std::array<char, NUM_LOG_LEVELS> const & GetLogLevelNames();

using AtomicLogLevel = std::atomic<LogLevel>;
using LogMessageFn = void (*)(LogLevel level, SrcPoint const &, std::string const &);

LogLevel GetDefaultLogLevel();
LogLevel GetDefaultLogAbortLevel();

extern LogMessageFn LogMessage;
extern AtomicLogLevel g_LogLevel;
extern AtomicLogLevel g_LogAbortLevel;

/// @return Pointer to previous message function.
LogMessageFn SetLogMessageFn(LogMessageFn fn);

void LogMessageDefault(LogLevel level, SrcPoint const & srcPoint, std::string const & msg);
void LogMessageTests(LogLevel level, SrcPoint const & srcPoint, std::string const & msg);

// Scope guard to temporarily suppress a specific log level and all lower ones.
//
// For example, in unit tests:
// {
//   // Only LERROR and LCRITICAL log messages will be printed.
//   ScopedLogLevelChanger defaultChanger;
//   // Call a function that has LDEBUG/LINFO/LWARNING logs that you want to suppress.
//   TEST(func(), ());
// }
struct ScopedLogLevelChanger
{
  explicit ScopedLogLevelChanger(LogLevel temporaryLogLevel = LERROR) { g_LogLevel = temporaryLogLevel; }

  ~ScopedLogLevelChanger() { g_LogLevel = m_old; }

  LogLevel m_old = g_LogLevel;
};

struct ScopedLogAbortLevelChanger
{
  explicit ScopedLogAbortLevelChanger(LogLevel temporaryLogAbortLevel = LCRITICAL)
  {
    g_LogAbortLevel = temporaryLogAbortLevel;
  }

  ~ScopedLogAbortLevelChanger() { g_LogAbortLevel = m_old; }

  LogLevel m_old = g_LogAbortLevel;
};
}  // namespace base

using base::LCRITICAL;
using base::LDEBUG;
using base::LERROR;
using base::LINFO;
using base::LWARNING;
using base::NUM_LOG_LEVELS;

#define OM_LOG_IMPL(level, src, msg)                                                   \
  do                                                                                   \
  {                                                                                    \
    if (::base::LogLevel const omLogLevel = (level); omLogLevel >= ::base::g_LogLevel) \
      ::base::LogMessage(omLogLevel, src, ::base::Message msg);                        \
  }                                                                                    \
  while (false)

// Example: LOG(LINFO, ("Loaded", count, "items"));
#define LOG(level, msg)       OM_LOG_IMPL(level, SRC(), msg)
#define LOG_SHORT(level, msg) OM_LOG_IMPL(level, ::base::SrcPoint(), msg)

// Provides logging despite of |g_LogLevel|.
#define LOG_FORCE(level, msg)                              \
  do                                                       \
  {                                                        \
    ::base::LogMessage(level, SRC(), ::base::Message msg); \
  }                                                        \
  while (false)

// Conditional log. Logs @msg with level @level in case when @X returns false.
#define CLOG(level, X, msg)                              \
  do                                                     \
  {                                                      \
    if (!(X))                                            \
      LOG(level, ("CLOG(" #X ")", ::base::Message msg)); \
  }                                                      \
  while (false)
