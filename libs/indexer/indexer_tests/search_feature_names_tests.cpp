#include "testing/testing.hpp"

#include "generator/generator_tests_support/test_feature.hpp"
#include "generator/generator_tests_support/test_with_classificator.hpp"
#include "generator/generator_tests_support/test_with_custom_mwms.hpp"

#include "indexer/classificator.hpp"
#include "indexer/editable_map_object.hpp"
#include "indexer/feature.hpp"
#include "indexer/search_feature_names.hpp"

#include <set>
#include <string>
#include <utility>

namespace search_feature_names_tests
{
using namespace generator::tests_support;

using AliasSet = std::set<std::pair<int8_t, std::string>>;

AliasSet GetAliases(FeatureType & feature, bool & refs, indexer::SynonymsHolder const * synonyms = nullptr)
{
  AliasSet aliases;
  refs = indexer::ForEachSearchAlias(feature, [&](int8_t lang, std::string_view name) { aliases.emplace(lang, name); },
                                     synonyms);
  return aliases;
}

osm::EditableMapObject MakeObject(base::StringIL const & type, std::string_view name = "Display name")
{
  osm::EditableMapObject object;
  object.SetType(classif().GetTypeByPath(type));
  object.SetMercator({0, 0});
  object.SetName(name, StringUtf8Multilang::kDefaultCode);
  return object;
}

UNIT_CLASS_TEST(TestWithClassificator, SearchFeatureNames_Metadata)
{
  auto object = MakeObject({"aeroway", "aerodrome"});
  object.SetMetadata(feature::Metadata::FMD_AIRPORT_IATA, "VKO");
  object.SetMetadata(feature::Metadata::FMD_OPERATOR, "Airport operator");
  auto feature = FeatureType::CreateFromMapObject(object);
  bool refs;
  AliasSet const expected = {{StringUtf8Multilang::kDefaultCode, "VKO"},
                             {StringUtf8Multilang::kDefaultCode, "Airport operator"}};
  TEST_EQUAL(GetAliases(*feature, refs), expected, ());
  TEST(!refs, ());
  TEST_EQUAL(feature->GetDefaultName(), "Display name", ());

  // IATA metadata must not make a non-airport match an airport code.
  object.SetType(classif().GetTypeByPath({"amenity", "atm"}));
  object.SetMetadata(feature::Metadata::FMD_OPERATOR, "Sberbank");
  object.SetName("", StringUtf8Multilang::kDefaultCode);
  feature = FeatureType::CreateFromMapObject(object);
  AliasSet const atm = {{StringUtf8Multilang::kDefaultCode, "Sberbank"}};
  TEST_EQUAL(GetAliases(*feature, refs), atm, ());
  TEST(!refs, ());
  TEST(feature->GetNames().IsEmpty(), ());
}

UNIT_CLASS_TEST(TestWithClassificator, SearchFeatureNames_Brands)
{
  auto object = MakeObject({"amenity", "fast_food"});
  object.SetMetadata(feature::Metadata::FMD_BRAND, "Unlisted test brand");
  auto feature = FeatureType::CreateFromMapObject(object);
  bool refs;
  AliasSet const raw = {{StringUtf8Multilang::kDefaultCode, "Unlisted test brand"}};
  TEST_EQUAL(GetAliases(*feature, refs), raw, ());
  TEST(!refs, ());

  object.SetMetadata(feature::Metadata::FMD_BRAND, "mcdonalds");
  feature = FeatureType::CreateFromMapObject(object);
  auto const aliases = GetAliases(*feature, refs);
  TEST(aliases.contains({StringUtf8Multilang::kEnglishCode, "McDonald's"}), (aliases));
  TEST(aliases.contains({StringUtf8Multilang::GetLangIndex("ru"), "МакДональдс"}), (aliases));
  TEST(!aliases.contains({StringUtf8Multilang::kDefaultCode, "Display name"}), (aliases));
  TEST(!refs, ());
  TEST_EQUAL(feature->GetDefaultName(), "Display name", ());
}

UNIT_CLASS_TEST(TestWithClassificator, SearchFeatureNames_Localities)
{
  indexer::SynonymsHolder const synonyms;
  auto object = MakeObject({"place", "country"}, "United States of America");
  auto feature = FeatureType::CreateFromMapObject(object);
  bool refs;
  TEST(GetAliases(*feature, refs).empty(), ());
  auto const aliases = GetAliases(*feature, refs, &synonyms);
  for (auto const * name : {"US", "USA", "США"})
    TEST(aliases.contains({StringUtf8Multilang::kDefaultCode, name}), (name, aliases));
  TEST(!refs, ());
  TEST_EQUAL(feature->GetDefaultName(), "United States of America", ());

  object = MakeObject({"place", "state"}, "California");
  feature = FeatureType::CreateFromMapObject(object);
  AliasSet const state = {{StringUtf8Multilang::kDefaultCode, "CA"}};
  TEST_EQUAL(GetAliases(*feature, refs, &synonyms), state, ());

  object.SetType(classif().GetTypeByPath({"place", "city"}));
  feature = FeatureType::CreateFromMapObject(object);
  TEST(GetAliases(*feature, refs, &synonyms).empty(), ());
}

UNIT_CLASS_TEST(TestWithCustomMwms, SearchFeatureNames_RoadReferences)
{
  TestStreet road({{0, 0}, {0.01, 0.01}}, "Original road name", "en");
  road.SetRoadNumber("M2;ru:national/M-11");
  TestStreet interpolation({{0, 0.01}, {0.01, 0}}, "", "en");
  interpolation.SetType({"addr:interpolation", "even"});
  interpolation.SetRoadNumber("20:40");
  auto const id = BuildCountry("SearchFeatureNames", [&](TestMwmBuilder & builder)
  {
    builder.Add(road);
    builder.Add(interpolation);
  });

  FeaturesLoaderGuard loader(m_dataSource, id);
  TEST_EQUAL(loader.GetNumFeatures(), 2, ());
  bool foundRoad = false;
  bool foundInterpolation = false;
  for (uint32_t index = 0; index < loader.GetNumFeatures(); ++index)
  {
    auto feature = loader.GetFeatureByIndex(index);
    TEST(feature, (index));
    bool refs;
    auto const aliases = GetAliases(*feature, refs);
    if (road.Matches(*feature))
    {
      foundRoad = true;
      AliasSet const expected = {{StringUtf8Multilang::kDefaultCode, "M2"},
                                 {StringUtf8Multilang::kDefaultCode, "M-11"}};
      TEST_EQUAL(aliases, expected, ());
      TEST(refs, ());
      TEST_EQUAL(feature->GetDefaultName(), "Original road name", ());
    }
    else if (interpolation.Matches(*feature))
    {
      foundInterpolation = true;
      TEST(aliases.empty(), (aliases));
      TEST(!refs, ());
      TEST_EQUAL(feature->GetRef(), "20:40", ());
    }
  }
  TEST(foundRoad && foundInterpolation, ());
}
}  // namespace search_feature_names_tests
