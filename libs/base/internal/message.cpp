#include "message.hpp"

#include "base/gmtime.hpp"
#include "base/timer.hpp"

#include <iomanip>
#include <locale>

#include <utf8/unchecked.h>

namespace internal
{
std::string ToUtf8(std::u16string_view utf16)
{
  std::string utf8;
  utf8::unchecked::utf16to8(utf16.begin(), utf16.end(), std::back_inserter(utf8));
  return utf8;
}

std::string ToUtf8(std::u32string_view utf32)
{
  std::string utf8;
  utf8::unchecked::utf32to8(utf32.begin(), utf32.end(), std::back_inserter(utf8));
  return utf8;
}
}  // namespace internal

std::string DebugPrint(std::chrono::time_point<std::chrono::system_clock> const & ts)
{
  // std::ctime() is not thread-safe, and std::strftime() takes the names of LC_TIME.
  auto const time = std::chrono::system_clock::to_time_t(ts);
  std::tm const tm = base::LocalTime(time);
  // No local time: the Windows CRT doesn't convert a time before 1970 and sets the fields to -1.
  if (tm.tm_mday <= 0)
    return base::TimestampToString(time);
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::put_time(&tm, "%a %b %e %H:%M:%S %Y");
  return out.str();
}
