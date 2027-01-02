#include "platform/localization.hpp"

#include "base/gmtime.hpp"

#include <QtCore/QCoreApplication>

#include <algorithm>
#include <ctime>

namespace platform
{
std::string GetLocalizedTypeName(std::string const & type)
{
  auto key = "type." + type;
  std::replace(key.begin(), key.end(), '-', '.');
  std::replace(key.begin(), key.end(), ':', '_');
  auto const translated = QCoreApplication::translate(nullptr, key.c_str());
  // Command-line clients do not install catalogs and retain the readable classificator name.
  return translated == QString::fromStdString(key) ? type : translated.toStdString();
}

std::string GetLocalizedBrandName(std::string const & brand)
{
  return brand;
}

std::string GetLocalizedString(std::string const & key)
{
  return QCoreApplication::translate(nullptr, key.c_str()).toStdString();
}

std::string GetCurrencySymbol(std::string const & currencyCode)
{
  return currencyCode;
}

std::string GetLocalizedMyPositionBookmarkName()
{
  std::tm const tm = base::LocalTime(std::time(nullptr));
  char buf[100] = {0};
  (void)std::strftime(buf, sizeof(buf), "%Ec", &tm);
  return buf;
}
}  // namespace platform
