#include "indexer/cuisines.hpp"

#include "indexer/classificator.hpp"

#include "platform/localization.hpp"
#include "platform/preferred_languages.hpp"

#include <algorithm>
#include <functional>

namespace osm
{
AllCuisines GetCuisines()
{
  AllCuisines cuisines;
  auto const & c = classif();
  c.GetObject(c.GetTypeByPath({"cuisine"}))
      ->ForEachObject([&](ClassifObject const & o)
  {
    auto const & name = o.GetName();
    cuisines.emplace_back(name, platform::GetLocalizedTypeName("cuisine-" + name));
  });

  platform::StringCollator const collator(languages::GetCurrentUiLocale());
  std::ranges::sort(cuisines, std::cref(collator), &AllCuisines::value_type::second);
  return cuisines;
}
}  // namespace osm
