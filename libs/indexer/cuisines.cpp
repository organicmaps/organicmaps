#include "indexer/cuisines.hpp"

#include "indexer/classificator.hpp"

#include "platform/localization.hpp"
#include "platform/preferred_languages.hpp"

#include <algorithm>
#include <functional>

namespace osm
{
Cuisines::Cuisines()
{
  auto const & c = classif();

  /// @todo Better to have GetObjectByPath().
  // Assume that "cuisine" hierarchy is one-level.
  uint32_t const cuisineType = c.GetTypeByPath({"cuisine"});
  c.GetObject(cuisineType)
      ->ForEachObject([this](ClassifObject const & o)
  {
    auto const & name = o.GetName();
    m_allCuisines.emplace_back(name, platform::GetLocalizedTypeName("cuisine-" + name));
  });

  platform::StringCollator const collator(languages::GetCurrentOrig());
  std::ranges::sort(m_allCuisines, std::cref(collator), &AllCuisines::value_type::second);
}

// static
Cuisines const & Cuisines::Instance()
{
  static Cuisines instance;
  return instance;
}

std::string const & Cuisines::Translate(std::string const & singleCuisine) const
{
  static std::string const kEmptyString;
  auto const it = std::find_if(m_allCuisines.begin(), m_allCuisines.end(),
                               [&](auto const & cuisine) { return cuisine.first == singleCuisine; });
  if (it != m_allCuisines.end())
    return it->second;
  return kEmptyString;
}

AllCuisines const & Cuisines::AllSupportedCuisines() const
{
  return m_allCuisines;
}
}  // namespace osm
