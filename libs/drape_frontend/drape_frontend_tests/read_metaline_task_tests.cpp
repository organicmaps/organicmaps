#include "testing/testing.hpp"

#include "drape_frontend/map_data_provider.hpp"
#include "drape_frontend/read_metaline_task.hpp"

#include "indexer/classificator_loader.hpp"
#include "indexer/data_source.hpp"

#include "platform/local_country_file.hpp"

#include <limits>
#include <string_view>
#include <utility>
#include <vector>

namespace read_metaline_task_tests
{
size_t constexpr kNever = std::numeric_limits<size_t>::max();

df::MapDataProvider MakeProvider(DataSource const & dataSource, df::MapDataProvider::TReadFeaturesFn readFeatures)
{
  return df::MapDataProvider([](auto const &, auto const &, int) {}, std::move(readFeatures), dataSource,
                             [](std::string_view) { return true; }, [](auto const &, int) {}, [](auto const &, auto)
  { return false; }, [](auto const &, auto) {}, [](auto const &) { return false; }, [](auto const &...) {});
}

UNIT_TEST(ReadMetalineTask_DeadHandleIsNoOp)
{
  FrozenDataSource dataSource;
  auto model = MakeProvider(dataSource, [](auto const &, auto const &) { TEST(false, ("Map is not registered")); });
  df::ReadMetalineTask task(model, MwmSet::MwmId{});
  task.Run();

  df::MetalineCache cache;
  TEST(!task.UpdateCache(cache), ());
  TEST(cache.empty(), ());
}

UNIT_TEST(ReadMetalineTask_RetiredMapIsNoOp)
{
  classificator::Load();
  auto const file = platform::LocalCountryFile::MakeForTesting("minsk-pass");
  FrozenDataSource dataSource;
  auto const [mwmId, result] = dataSource.RegisterMap(file);
  TEST_EQUAL(result, MwmSet::RegResult::Success, ());

  auto const existingReader = dataSource.GetMwmHandleById(mwmId);
  TEST(existingReader.IsAlive(), ());
  TEST(!dataSource.DeregisterMap(file.GetCountryFile()), ());
  TEST(mwmId.IsAlive() && !mwmId.GetInfo()->IsRegistered(), ());

  auto model = MakeProvider(dataSource, [](auto const &, auto const &) { TEST(false, ("Map is already retiring")); });
  df::ReadMetalineTask task(model, mwmId);
  task.Run();

  df::MetalineCache cache;
  TEST(!task.UpdateCache(cache), ());
  TEST(cache.empty(), ());
}

// Reads the metalines of the test map, which is deregistered (like on its update or deletion)
// before the features reading number |deregisterOnRead|.
// Returns the numbers of the features readings and of the features with a metaline.
std::pair<size_t, size_t> ReadMetalines(size_t deregisterOnRead)
{
  auto const file = platform::LocalCountryFile::MakeForTesting("minsk-pass");
  FrozenDataSource dataSource;
  auto const [mwmId, regResult] = dataSource.RegisterMap(file);
  TEST_EQUAL(regResult, MwmSet::RegResult::Success, ());

  size_t readsCount = 0;
  auto model = MakeProvider(dataSource, [&](auto const & fn, std::vector<FeatureID> const & ids)
  {
    if (readsCount++ == deregisterOnRead)
      TEST(dataSource.DeregisterMap(file.GetCountryFile()), ());
    dataSource.ReadFeatures(fn, ids);
  });

  df::ReadMetalineTask task(model, mwmId);
  task.Run();

  df::MetalineCache cache;
  task.UpdateCache(cache);
  return {readsCount, cache.size()};
}

UNIT_TEST(ReadMetalineTask_SkipsMetalineWithOnlyOneAvailableFeature)
{
  classificator::Load();
  FrozenDataSource dataSource;
  auto const [mwmId, result] = dataSource.RegisterMap(platform::LocalCountryFile::MakeForTesting("minsk-pass"));
  TEST_EQUAL(result, MwmSet::RegResult::Success, ());

  df::ReadMetalineTask * task = nullptr;
  size_t reads = 0;
  auto model = MakeProvider(dataSource, [&](auto const & fn, std::vector<FeatureID> const & ids)
  {
    ++reads;
    TEST_GREATER(ids.size(), 1, ());
    dataSource.ReadFeatures(fn, {ids.front()});
    task->Cancel();
  });
  df::ReadMetalineTask reader(model, mwmId);
  task = &reader;
  reader.Run();

  df::MetalineCache cache;
  TEST_EQUAL(reads, 1, ());
  TEST(!reader.UpdateCache(cache), ());
  TEST(cache.empty(), ());
}

UNIT_TEST(ReadMetalineTask_MwmDeregistered)
{
  classificator::Load();

  auto const [allReads, allFeatures] = ReadMetalines(kNever);
  TEST_GREATER(allReads, 2, ());
  TEST_GREATER(allFeatures, 0, ());

  // The task stops at the first reading of the deregistered map.
  auto const [reads0, features0] = ReadMetalines(0 /* deregisterOnRead */);
  TEST_EQUAL(reads0, 1, ());
  TEST_EQUAL(features0, 0, ());

  // The metalines which were read before are dropped.
  auto const [reads1, features1] = ReadMetalines(1 /* deregisterOnRead */);
  TEST_EQUAL(reads1, 2, ());
  TEST_EQUAL(features1, 0, ());
}
}  // namespace read_metaline_task_tests
