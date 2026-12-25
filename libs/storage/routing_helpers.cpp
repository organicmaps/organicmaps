#include "storage/routing_helpers.hpp"

#include "geometry/mercator.hpp"

namespace routing
{

std::unique_ptr<m4::Tree<NumMwmId>> MakeNumMwmTree(NumMwmIds const & numMwmIds,
                                                   storage::CountryInfoGetter const & countryInfoGetter)
{
  auto tree = std::make_unique<m4::Tree<NumMwmId>>();

  numMwmIds.ForEachId([&](NumMwmId numMwmId)
  {
    auto const & countryName = numMwmIds.GetFile(numMwmId).GetName();
    mercator::ForEachRectWrapped(countryInfoGetter.GetLimitRectForLeaf(countryName),
                                 [&](m2::RectD const & rect) { tree->Add(numMwmId, rect); });
  });

  return tree;
}

std::unique_ptr<NumMwmIds> CreateNumMwmIds(storage::Storage const & storage)
{
  auto numMwmIds = std::make_unique<NumMwmIds>();
  storage.ForEachCountry([&](platform::CountryFile const & country) { numMwmIds->RegisterFile(country); });
  return numMwmIds;
}

}  // namespace routing
