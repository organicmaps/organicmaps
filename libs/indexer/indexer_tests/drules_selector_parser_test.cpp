#include "testing/testing.hpp"

#include "indexer/classificator.hpp"
#include "indexer/drawing_rules.hpp"
#include "indexer/drules_selector.hpp"
#include "indexer/drules_selector_parser.hpp"
#include "indexer/feature.hpp"
#include "indexer/feature_visibility.hpp"
#include "indexer/map_object.hpp"

#include <initializer_list>
#include <utility>

namespace drules_selector_parser_test
{
using namespace drule;
using namespace std;

UNIT_TEST(ExtraTag_RulesUseTheirOwnClassifier)
{
  Classificator tree;
  auto * root = tree.GetMutableRoot();
  root->Add("highway")->Add("service");
  root->Add("hwtag")->Add("oneway");
  root->Add("psurface")->Add("paved_good");
  root->Sort();
  auto const service = tree.GetTypeByPath({"highway", "service"});
  auto const oneway = tree.GetTypeByPath({"hwtag", "oneway"});
  auto const paved = tree.GetTypeByPath({"psurface", "paved_good"});

  DrulesFormat format;
  format.variants = {"fixture"};
  format.colors = {{0xff228844}};
  format.ruleCounts[kRuleLines] = 2;
  auto & entry = format.types.emplace_back();
  entry.name = "highway-service";
  for (auto const & [predicate, width] : {pair{"extra_tag=hwtag=oneway", 3.0f}, pair{"extra_tag!=hwtag=oneway", 1.0f}})
  {
    auto & element = entry.elements.emplace_back();
    element.scale = 15;
    element.applyIf = {predicate};
    auto & line = element.lines.emplace_back();
    line.width = width;
    line.priority = 100;
  }
  RulesHolder holder;
  holder.LoadFromFormat(format, 0, tree);
  KeysT original;
  tree.GetObject(service)->GetSuitable(15, feature::GeomType::Line, original);
  TEST_EQUAL(original.size(), 2, ());

  class Road : public osm::MapObject
  {
  public:
    explicit Road(initializer_list<uint32_t> types)
    {
      m_geomType = feature::GeomType::Line;
      m_points = {{0, 0}, {0.01, 0.01}};
      m_types.Assign(types.begin(), types.end());
    }
  };

  auto checkWidth = [&](initializer_list<uint32_t> types, float expected)
  {
    auto road = FeatureType::CreateFromMapObject(Road(types));
    auto selected = original;
    feature::FilterRulesByRuntimeSelector(*road, 15, holder, selected);
    TEST_EQUAL(selected.size(), 1, ());
    TEST_EQUAL(holder.Find(selected.front())->GetLine()->width, expected, ());
  };
  checkWidth({paved, oneway, service}, 3.0f);
  checkWidth({paved, service}, 1.0f);
}

UNIT_TEST(ExtraTag_TypeSelectors)
{
  Classificator c;
  auto * root = c.GetMutableRoot();
  auto * highway = root->Add("highway");
  highway->Add("path")->Add("bicycle");
  highway->Add("tertiary");
  root->Sort();
  FeatureType path(FeatureID{}, c.GetTypeByPath({"highway", "path", "bicycle"}));
  FeatureType road(FeatureID{}, c.GetTypeByPath({"highway", "tertiary"}));
  auto parent = ParseSelector({"extra_tag= highway = path "}, c);
  auto nested = ParseSelector({"extra_tag=highway=path=bicycle"}, c);
  TEST(parent && nested, ());
  TEST(parent->Test(path, 15), ());
  TEST(nested->Test(path, 15), ());
  TEST(!parent->Test(road, 15), ());
  FeatureType plainPath(FeatureID{}, c.GetTypeByPath({"highway", "path"}));
  auto conjunction = ParseSelector({"extra_tag=highway=path", "extra_tag!=highway=path=bicycle"}, c);
  TEST(conjunction, ());
  TEST(conjunction->Test(plainPath, 15), ());
  TEST(!conjunction->Test(path, 15), ());
  TEST(!conjunction->Test(road, 15), ());
  for (auto const * invalid : {"extra_tag", "!extra_tag", "extra_tag<highway=path", "extra_tag=does_not_exist",
                               "extra_tag=highway==path", "extra_tag=highway=path="})
    TEST(!ParseSelector({invalid}, c), (invalid));
  TEST(!ParseSelector({"extra_tag=highway=path", "extra_tag=does_not_exist"}, c), ());
}

UNIT_TEST(TestDruleSelectorIsSet)
{
  SelectorExpression e;
  TEST(ParseSelector("name", e), ());

  TEST_EQUAL("name", e.m_tag, ());
  TEST_EQUAL("", e.m_value, ());
  TEST_EQUAL(SelectorOperatorIsSet, e.m_operator, ());
}

UNIT_TEST(TestDruleSelectorIsSet2)
{
  SelectorExpression e;
  TEST(ParseSelector("bbox_area", e), ());

  TEST_EQUAL("bbox_area", e.m_tag, ());
  TEST_EQUAL("", e.m_value, ());
  TEST_EQUAL(SelectorOperatorIsSet, e.m_operator, ());
}

UNIT_TEST(TestDruleSelectorIsNotSet)
{
  SelectorExpression e;
  TEST(ParseSelector("!name", e), ());

  TEST_EQUAL("name", e.m_tag, ());
  TEST_EQUAL("", e.m_value, ());
  TEST_EQUAL(SelectorOperatorIsNotSet, e.m_operator, ());
}

UNIT_TEST(TestDruleSelectorIsNotSet2)
{
  SelectorExpression e;
  TEST(ParseSelector("!bbox_area", e), ());

  TEST_EQUAL("bbox_area", e.m_tag, ());
  TEST_EQUAL("", e.m_value, ());
  TEST_EQUAL(SelectorOperatorIsNotSet, e.m_operator, ());
}

UNIT_TEST(TestDruleSelectorEqual)
{
  SelectorExpression e;
  TEST(ParseSelector("population=1000", e), ());

  TEST_EQUAL("population", e.m_tag, ());
  TEST_EQUAL("1000", e.m_value, ());
  TEST_EQUAL(SelectorOperatorEqual, e.m_operator, ());
}

UNIT_TEST(TestDruleSelectorNotEqual)
{
  SelectorExpression e;
  TEST(ParseSelector("population!=1000", e), ());

  TEST_EQUAL("population", e.m_tag, ());
  TEST_EQUAL("1000", e.m_value, ());
  TEST_EQUAL(SelectorOperatorNotEqual, e.m_operator, ());
}

UNIT_TEST(TestDruleSelectorLess)
{
  SelectorExpression e;
  TEST(ParseSelector("population<1000", e), ());

  TEST_EQUAL("population", e.m_tag, ());
  TEST_EQUAL("1000", e.m_value, ());
  TEST_EQUAL(SelectorOperatorLess, e.m_operator, ());
}

UNIT_TEST(TestDruleSelectorLess2)
{
  SelectorExpression e;
  TEST(ParseSelector("bbox_area<1000", e), ());

  TEST_EQUAL("bbox_area", e.m_tag, ());
  TEST_EQUAL("1000", e.m_value, ());
  TEST_EQUAL(SelectorOperatorLess, e.m_operator, ());
}

UNIT_TEST(TestDruleSelectorGreater)
{
  SelectorExpression e;
  TEST(ParseSelector("population>1000", e), ());

  TEST_EQUAL("population", e.m_tag, ());
  TEST_EQUAL("1000", e.m_value, ());
  TEST_EQUAL(SelectorOperatorGreater, e.m_operator, ());
}

UNIT_TEST(TestDruleSelectorGreater2)
{
  SelectorExpression e;
  TEST(ParseSelector("bbox_area>1000", e), ());

  TEST_EQUAL("bbox_area", e.m_tag, ());
  TEST_EQUAL("1000", e.m_value, ());
  TEST_EQUAL(SelectorOperatorGreater, e.m_operator, ());
}

UNIT_TEST(TestDruleSelectorLessOrEqual)
{
  SelectorExpression e;
  TEST(ParseSelector("population<=1000", e), ());

  TEST_EQUAL("population", e.m_tag, ());
  TEST_EQUAL("1000", e.m_value, ());
  TEST_EQUAL(SelectorOperatorLessOrEqual, e.m_operator, ());
}

UNIT_TEST(TestDruleSelectorGreaterOrEqual)
{
  SelectorExpression e;
  TEST(ParseSelector("population>=1000", e), ());

  TEST_EQUAL("population", e.m_tag, ());
  TEST_EQUAL("1000", e.m_value, ());
  TEST_EQUAL(SelectorOperatorGreaterOrEqual, e.m_operator, ());
}

UNIT_TEST(TestDruleSelectorInvalid)
{
  char const * const badFormats[] = {
      "",         "=badformat", "!=badformat",   ">badformat", "<badformat", ">=badformat", "<=badformat",
      "bad$name", "!bad$name",  "bad$name=1000",
  };

  for (auto e : badFormats)
  {
    SelectorExpression expr;
    TEST_EQUAL(false, ParseSelector(e, expr), ("string is", e));
  }
}

UNIT_TEST(PopulationSelector_Smoke)
{
  TEST(ParseSelector({"population<1000"}, classif()), ());
  TEST(ParseSelector({"population>1000"}, classif()), ());
  TEST(ParseSelector({"population>=1000", "population<=1000000"}, classif()), ());
}

UNIT_TEST(NameSelector_Smoke)
{
  TEST(ParseSelector({"name"}, classif()), ());
  TEST(ParseSelector({"!name"}, classif()), ());
}

UNIT_TEST(InvalidSelector_Smoke)
{
  TEST(!ParseSelector({""}, classif()), ());
  TEST(!ParseSelector({"population>=1000", "population<=1000000", ""}, classif()), ());
}

}  // namespace drules_selector_parser_test
