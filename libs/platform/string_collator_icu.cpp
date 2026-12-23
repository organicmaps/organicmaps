#include "platform/localization.hpp"

#include "base/assert.hpp"
#include "base/logging.hpp"

#include <unicode/coll.h>
#include <unicode/locid.h>

#include <memory>
#include <string>

namespace platform
{
namespace
{
class IcuStringCollator final : public StringCollator
{
public:
  explicit IcuStringCollator(std::string const & locale)
  {
    UErrorCode status = U_ZERO_ERROR;
    m_collator.reset(icu::Collator::createInstance(icu::Locale(locale.c_str()), status));
    if (U_SUCCESS(status))
      m_collator->setAttribute(UCOL_NUMERIC_COLLATION, UCOL_ON, status);
    if (U_FAILURE(status))
    {
      // Android unpacks the ICU data file at start, which fails when the storage is full.
      LOG(LWARNING, ("Can't create a collator for", locale, u_errorName(status)));
      m_collator.reset();
    }
  }

  bool Less(std::string const & lhs, std::string const & rhs) const override
  {
    if (!m_collator)
      return lhs < rhs;

    UErrorCode status = U_ZERO_ERROR;
    auto const result = m_collator->compareUTF8(lhs, rhs, status);
    ASSERT(U_SUCCESS(status), (u_errorName(status)));
    return result == UCOL_LESS;
  }

private:
  std::unique_ptr<icu::Collator> m_collator;
};
}  // namespace

std::unique_ptr<StringCollator> CreateStringCollator(std::string const & locale)
{
  return std::make_unique<IcuStringCollator>(locale);
}
}  // namespace platform
