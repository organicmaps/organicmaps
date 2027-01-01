#include "message.hpp"

#include "std/target_os.hpp"

#include <ctime>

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

std::string DebugPrint(std::chrono::system_clock::time_point const & ts)
{
  auto const t = std::chrono::system_clock::to_time_t(ts);
  char buffer[26];  // ctime includes a trailing newline and a null terminator.
#ifdef OMIM_OS_WINDOWS
  if (ctime_s(buffer, sizeof(buffer), &t) != 0)
#else
  if (!ctime_r(&t, buffer))
#endif
    return std::to_string(t);
  std::string result(buffer);
  result.pop_back();
  return result;
}
