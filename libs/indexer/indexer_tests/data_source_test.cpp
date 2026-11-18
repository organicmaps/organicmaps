#include "testing/testing.hpp"

#include "generator/generator_tests_support/test_feature.hpp"
#include "generator/generator_tests_support/test_with_custom_mwms.hpp"

#include "indexer/data_header.hpp"
#include "indexer/data_source.hpp"
#include "indexer/feature_source.hpp"
#include "indexer/mwm_set.hpp"
#include "indexer/unique_index.hpp"

#include "coding/internal/file_data.hpp"

#include "platform/country_file.hpp"
#include "platform/local_country_file.hpp"
#include "platform/platform.hpp"

#include "base/file_name_utils.hpp"
#include "base/logging.hpp"
#include "base/macros.hpp"
#include "base/scope_guard.hpp"
#include "base/stl_helpers.hpp"

#include <algorithm>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace data_source_test
{
using platform::CountryFile;
using platform::LocalCountryFile;

class DataSourceTest : public MwmSet::Observer
{
public:
  DataSourceTest() { TEST(m_dataSource.AddObserver(*this), ()); }

  ~DataSourceTest() override { TEST(m_dataSource.RemoveObserver(*this), ()); }

  void ExpectRegistered(platform::LocalCountryFile const & localFile)
  {
    AddEvent(m_expected, MwmSet::Event::TYPE_REGISTERED, localFile);
  }

  void ExpectDeregistered(platform::LocalCountryFile const & localFile)
  {
    AddEvent(m_expected, MwmSet::Event::TYPE_DEREGISTERED, localFile);
  }

  // Checks expectations and clears them.
  bool CheckExpectations()
  {
    bool ok = true;
    if (m_actual != m_expected)
    {
      LOG(LINFO, ("Check failed. Expected:", m_expected, "actual:", m_actual));
      ok = false;
    }
    m_actual.clear();
    m_expected.clear();
    return ok;
  }

  // MwmSet::Observer overrides:
  void OnMapRegistered(platform::LocalCountryFile const & localFile) override
  {
    AddEvent(m_actual, MwmSet::Event::TYPE_REGISTERED, localFile);
  }

  void OnMapDeregistered(platform::LocalCountryFile const & localFile) override
  {
    AddEvent(m_actual, MwmSet::Event::TYPE_DEREGISTERED, localFile);
  }

protected:
  template <typename... TArgs>
  void AddEvent(std::vector<MwmSet::Event> & events, TArgs... args)
  {
    events.emplace_back(std::forward<TArgs>(args)...);
  }

  FrozenDataSource m_dataSource;
  std::vector<MwmSet::Event> m_expected;
  std::vector<MwmSet::Event> m_actual;
};

UNIT_CLASS_TEST(DataSourceTest, Parse)
{
  UNUSED_VALUE(m_dataSource.RegisterMap(platform::LocalCountryFile::MakeForTesting("minsk-pass")));

  // Make sure that index is actually parsed.
  m_dataSource.ForEachInScale([](FeatureType &) { return; }, 15);
}

UNIT_CLASS_TEST(DataSourceTest, StatusNotifications)
{
  std::string const mapsDir = GetPlatform().ResourcesDir();
  CountryFile const country("minsk-pass");

  // These two classes point to the same file, but will be considered
  // by DataSource as distinct files because versions are artificially set
  // to different numbers.
  LocalCountryFile const file1(mapsDir, country, 1 /* version */);
  LocalCountryFile const file2(mapsDir, country, 2 /* version */);

  MwmSet::MwmId id1;

  // Checks that observers are triggered after map registration.
  {
    auto result = m_dataSource.RegisterMap(file1);
    TEST_EQUAL(MwmSet::RegResult::Success, result.second, ());

    id1 = result.first;
    TEST(id1.IsAlive(), ());

    ExpectRegistered(file1);
    TEST(CheckExpectations(), ());
  }

  // Checks that map can't registered twice.
  {
    auto result = m_dataSource.RegisterMap(file1);
    TEST_EQUAL(MwmSet::RegResult::VersionAlreadyExists, result.second, ());

    TEST(result.first.IsAlive(), ());
    TEST_EQUAL(id1, result.first, ());

    TEST(CheckExpectations(), ());
  }

  // Checks that observers are notified when map is updated.
  MwmSet::MwmId id2;
  {
    auto result = m_dataSource.RegisterMap(file2);
    TEST_EQUAL(MwmSet::RegResult::Success, result.second, ());

    id2 = result.first;
    TEST(id2.IsAlive(), ());
    TEST_NOT_EQUAL(id1, id2, ());

    ExpectDeregistered(file1);
    ExpectRegistered(file2);
    TEST(CheckExpectations(), ());
  }

  // Tries to deregister a map in presence of an active handle. Map
  // should be marked "to be removed" but can't be deregistered. After
  // leaving the inner block the map should be deregistered.
  {
    {
      MwmSet::MwmHandle const handle = m_dataSource.GetMwmHandleByCountryFile(country);
      TEST(handle.IsAlive(), ());

      TEST(!m_dataSource.DeregisterMap(country), ());
      TEST(CheckExpectations(), ());
    }

    ExpectDeregistered(file2);
    TEST(CheckExpectations(), ());
  }
}
using DataSourceCoveringTest = generator::tests_support::TestWithCustomMwms;

UNIT_CLASS_TEST(DataSourceCoveringTest, FeatureIDsInCovering)
{
  using generator::tests_support::TestMwmBuilder;
  using generator::tests_support::TestPOI;

  TestPOI const west({-2.0, 0.0}, "West", "en");
  TestPOI const east({2.0, 0.0}, "East", "en");
  TestPOI const gap({0.0, 0.0}, "Gap", "en");
  auto const id = BuildCountry("CoveringNativeA", [&](TestMwmBuilder & builder)
  {
    builder.Add(west);
    builder.Add(east);
    builder.Add(gap);
  });
  auto const otherId = BuildCountry("CoveringNativeB", [&](TestMwmBuilder & builder) { builder.Add(west); });

  auto const handle = m_dataSource.GetMwmHandleById(id);
  int const scale = handle.GetValue()->GetHeader().GetLastScale();
  auto makeCovering = [&]
  {
    covering::AggCovering result(scale);
    result.Add({-2.25, -0.25, -1.75, 0.25});
    result.Add({-2.1, -0.1, -1.6, 0.1});
    result.Add({1.75, -0.25, 2.25, 0.25});
    return result;
  };

  // One set is lent to all requests: the features read from one map must not hide the other's.
  CheckUniqueIndexes checkUnique;
  auto compareReaders = [&](MwmSet::MwmId const & mwmId, std::vector<std::string> const & expectedNames)
  {
    auto covering = makeCovering();
    std::vector<FeatureID> expected, actual;
    std::vector<std::string> names;
    m_dataSource.ForEachInCoveringForMWM([&](FeatureType & feature)
    {
      expected.push_back(feature.GetID());
      names.emplace_back(feature.GetName(StringUtf8Multilang::kEnglishCode));
    }, covering, scale, mwmId);
    std::sort(names.begin(), names.end());
    TEST_EQUAL(names, expectedNames, ());

    std::pair<uint32_t, uint32_t> const all(0, std::numeric_limits<uint32_t>::max());
    m_dataSource.ForEachFeatureIndexInCoveringForMWM([&](uint32_t index) { actual.emplace_back(mwmId, index); },
                                                     covering, scale, mwmId, all, &checkUnique);
    std::sort(expected.begin(), expected.end());
    // The indices come once and in the increasing order.
    TEST_EQUAL(actual, expected, ());

    // Only the features of the asked range.
    for (auto const & feature : expected)
    {
      std::vector<uint32_t> indices;
      m_dataSource.ForEachFeatureIndexInCoveringForMWM([&](uint32_t index)
      { indices.push_back(index); }, covering, scale, mwmId, {feature.m_index, feature.m_index + 1}, &checkUnique);
      TEST_EQUAL(indices, std::vector<uint32_t>{feature.m_index}, ());
    }
    m_dataSource.ForEachFeatureIndexInCoveringForMWM([](uint32_t index)
    { TEST(false, ("An empty range returned a feature", index)); }, covering, scale, mwmId, {0, 0});
  };

  compareReaders(id, {"East", "West"});
  compareReaders(otherId, {"West"});

  std::pair<uint32_t, uint32_t> const all(0, std::numeric_limits<uint32_t>::max());
  covering::AggCovering empty(scale);
  m_dataSource.ForEachFeatureIndexInCoveringForMWM(
      [](uint32_t index) { TEST(false, ("Empty covering returned a feature", index)); }, empty, scale, id, all);

  auto covering = makeCovering();
  m_dataSource.ForEachFeatureIndexInCoveringForMWM([](uint32_t index)
  { TEST(false, ("Invalid MWM returned a feature", index)); }, covering, scale, MwmSet::MwmId(), all);
}

UNIT_TEST(CheckUniqueIndexes_AcrossWords)
{
  CheckUniqueIndexes unique;
  auto const getAll = [&unique]
  {
    std::vector<uint32_t> indices;
    unique.ForEach([&indices](uint32_t index) { indices.push_back(index); });
    return indices;
  };

  // The indices of a word and of the words around it, added out of order.
  for (uint32_t const index : {64, 63, 0, 1000, 127, 128})
    TEST(unique.Add(index), (index));
  for (uint32_t const index : {0, 63, 64, 127, 128, 1000})
    TEST(!unique(index), (index));
  TEST(unique(65), ());
  TEST_EQUAL(getAll(), (std::vector<uint32_t>{0, 63, 64, 65, 127, 128, 1000}), ());

  unique.Clear();
  TEST(getAll().empty(), ());
  TEST(unique.Add(63), ());
  TEST(unique.Add(64), ());
  TEST_EQUAL(getAll(), (std::vector<uint32_t>{63, 64}), ());
}
}  // namespace data_source_test
