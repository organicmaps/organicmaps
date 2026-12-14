#include "indexer/drules_selector_parser.hpp"

#include "base/assert.hpp"
#include "base/string_utils.hpp"

namespace drule
{
namespace
{

bool IsTag(std::string_view str)
{
  // tag consists of a-z or A-Z letters or _ and not empty
  for (auto const c : str)
    if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && c != '_')
      return false;
  return !str.empty();
}

}  // namespace

bool ParseSelector(std::string const & str, SelectorExpression & e)
{
  // See https://wiki.openstreetmap.org/wiki/MapCSS/0.2
  // Now we support following expressions
  // [tag!=value]
  // [tag>=value]
  // [tag<=value]
  // [tag=value]
  // [tag>value]
  // [tag<value]
  // [!tag]
  // [tag]

  if (str.empty())
    return false;  // invalid format

  // [!tag]
  if (str[0] == '!')
  {
    std::string tag(str.begin() + 1, str.end());
    if (!IsTag(tag))
      return false;  // invalid format

    e.m_operator = SelectorOperatorIsNotSet;
    e.m_tag = std::move(tag);
    e.m_value.clear();
    return true;
  }

  // [tag]
  if (IsTag(str))
  {
    e.m_operator = SelectorOperatorIsSet;
    e.m_tag = str;
    e.m_value.clear();
    return true;
  }

  size_t pos = str.find_first_of("<>=");
  if (pos == std::string::npos || pos == 0)
    return false;
  size_t len = 1;

  // Resolve the full operator before checking its operand.
  SelectorOperatorType op = SelectorOperatorUnknown;
  if (str[pos] == '>')
  {
    op = SelectorOperatorGreater;
    if (str[pos + 1] == '=')
    {
      ++len;
      op = SelectorOperatorGreaterOrEqual;
    }
  }
  else if (str[pos] == '<')
  {
    op = SelectorOperatorLess;
    if (str[pos + 1] == '=')
    {
      ++len;
      op = SelectorOperatorLessOrEqual;
    }
  }
  else
  {
    ASSERT(str[pos] == '=', ());
    op = SelectorOperatorEqual;
    if (str[pos - 1] == '!')
    {
      --pos;
      ++len;
      op = SelectorOperatorNotEqual;
    }
  }

  std::string_view const expression(str);
  auto tag = expression.substr(0, pos);
  auto value = expression.substr(pos + len);
  strings::Trim(tag);
  strings::Trim(value);
  if (!IsTag(tag) || value.empty())
    return false;

  e.m_operator = op;
  e.m_tag = tag;
  e.m_value = value;
  return true;
}

}  // namespace drule
