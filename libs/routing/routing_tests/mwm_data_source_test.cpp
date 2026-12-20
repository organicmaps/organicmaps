#include "testing/testing.hpp"

#include "routing/data_source.hpp"
#include "routing/routing_exceptions.hpp"

#include "routing_common/num_mwm_id.hpp"

#include "indexer/data_source.hpp"

#include "platform/local_country_file.hpp"
#include "platform/platform.hpp"

#include "base/cancellable.hpp"

#include "defines.hpp"

#include <memory>
#include <string>

namespace mwm_data_source_test
{
using namespace routing;

// A map update (new version registered) during route calculation must not mix the versions.
UNIT_TEST(MwmDataSource_MapUpdatedDuringRouting)
{
  platform::CountryFile const country("minsk-pass");
  std::string const dir = GetPlatform().ResourcesDir();
  // The same file with different versions is a map update for DataSource.
  platform::LocalCountryFile const file1(dir, country, 1 /* version */);
  platform::LocalCountryFile const file2(dir, country, 2 /* version */);

  FrozenDataSource dataSource;
  auto const id1 = dataSource.RegisterMap(file1).first;
  TEST(id1.IsAlive(), ());

  auto numMwmIds = std::make_shared<NumMwmIds>();
  numMwmIds->RegisterFile(country);
  NumMwmId const numId = numMwmIds->GetId(country);

  MwmDataSource mwmDataSource(dataSource, numMwmIds);
  TEST_EQUAL(mwmDataSource.GetNumMwmId(id1), numId, ());

  auto const [id2, result] = dataSource.RegisterMap(file2);
  TEST_EQUAL(result, MwmSet::RegResult::Success, ());
  TEST_NOT_EQUAL(id1, id2, ());

  // The taken version stays until FreeHandles.
  TEST_EQUAL(mwmDataSource.GetMwmId(numId), id1, ());
  TEST_EQUAL(mwmDataSource.GetHandle(id1).GetId(), id1, ());

  // Features of the new version (e.g. snapped edges) can't be read with the old handle.
  TEST_THROW(mwmDataSource.GetNumMwmId(id2), RoutingException, ());

  // The next route calculation takes the new version.
  mwmDataSource.FreeHandles();
  TEST_EQUAL(mwmDataSource.GetMwmId(numId), id2, ());
  TEST_EQUAL(mwmDataSource.GetNumMwmId(id2), numId, ());
  TEST_EQUAL(mwmDataSource.GetHandle(id2).GetId(), id2, ());
}

// A map update cancels the route calculation before it registers the new version. So a handle taken
// after the cancellation can have the new version, while the cached route has the old one.
UNIT_TEST(MwmDataSource_CancelledCalculationTakesNoNewHandles)
{
  std::string const dir = GetPlatform().ResourcesDir();
  platform::CountryFile const country("minsk-pass");
  platform::CountryFile const world(WORLD_FILE_NAME);

  FrozenDataSource dataSource;
  auto numMwmIds = std::make_shared<NumMwmIds>();
  for (auto const & file : {country, world})
  {
    TEST_EQUAL(dataSource.RegisterMap(platform::LocalCountryFile(dir, file, 1 /* version */)).second,
               MwmSet::RegResult::Success, ());
    numMwmIds->RegisterFile(file);
  }
  NumMwmId const countryId = numMwmIds->GetId(country);
  NumMwmId const worldId = numMwmIds->GetId(world);

  base::Cancellable cancellable;
  MwmDataSource mwmDataSource(dataSource, numMwmIds);
  mwmDataSource.SetCancellable(cancellable);
  auto const id = mwmDataSource.GetHandle(countryId).GetId();

  cancellable.Cancel();
  TEST_EQUAL(mwmDataSource.GetHandle(countryId).GetId(), id, ());
  TEST_THROW(mwmDataSource.GetHandle(worldId), RoutingException, ());
  TEST_THROW(mwmDataSource.GetSectionStatus(worldId, ROUTING_FILE_TAG), RoutingException, ());

  // The next route calculation sets its own token.
  mwmDataSource.FreeHandles();
  TEST(mwmDataSource.GetHandle(worldId).IsAlive(), ());
}
}  // namespace mwm_data_source_test
