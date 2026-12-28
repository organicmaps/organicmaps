#include "testing/testing.hpp"

#include "drules_test_helpers.hpp"

#include "indexer/classificator.hpp"
#include "indexer/classificator_loader.hpp"
#include "indexer/drawing_rules.hpp"
#include "indexer/feature_data.hpp"
#include "indexer/feature_visibility.hpp"
#include "indexer/map_style_reader.hpp"

#include "platform/platform_tests_support/scoped_file.hpp"
#include "platform/platform_tests_support/writable_dir_changer.hpp"

#include "base/scope_guard.hpp"

#include <algorithm>

namespace drawing_rules_reload_tests
{
using platform::tests_support::ScopedFile;

UNIT_TEST(Designer_RuleReloadPreservesTypeIdentitiesAndUpdatesPriorities)
{
  auto & reader = GetStyleReader();
  auto const style = reader.GetCurrentStyle();
  auto const designer = reader.IsDesignerMode();
  reader.SetDesignerMode(true);
  reader.SetCurrentStyle(MapStyleDefaultLight);
  SCOPE_GUARD(restore, [&]
  {
    reader.SetDesignerMode(designer);
    reader.SetCurrentStyle(style);
    classificator::Load();
  });
  classificator::Load();

  auto & cl = classif();
  auto const bakery = cl.GetTypeByPath({"shop", "bakery"});
  auto const cafe = cl.GetTypeByPath({"amenity", "cafe"});
  auto const index = cl.GetIndexForType(bakery);
  auto const object = cl.GetObject(bakery);
  auto const range = feature::GetDrawableScaleRange(bakery);
  auto const background = drule::GetCurrentRules().GetBgColor(10);
  auto const preferred = [&]
  {
    feature::TypesHolder types(feature::GeomType::Point);
    types.Add(bakery);
    types.Add(cafe);
    types.SortBySpec();
    return types.front();
  };
  TEST_EQUAL(preferred(), cafe, ());

  auto format = drule::DecodeRules(MapStyleDefaultLight);
  auto const newColor = background ^ 0x00ffffff;
  for (auto & entry : format.types)
  {
    if (entry.name == "shop-bakery")
    {
      std::erase_if(entry.elements, [&](auto const & element) { return element.scale == range.first; });
      for (auto & element : entry.elements)
        if (element.symbol)
          element.symbol->priority = cl.GetObject(cafe)->GetMaxOverlaysPriority() + 1;
    }
    else if (entry.name == "natural-land")
    {
      for (auto const & element : entry.elements)
        if (element.scale == 10 && element.area)
          format.colors[0][element.area->color] = newColor;
    }
  }

  WritableDirChanger dir("designer_rule_reload");
  {
    ScopedFile edited("drules_default.bin", drules_format_tests::EncodeForTests(format));
    classificator::ReloadDrawingRules();
    TEST_EQUAL(cl.GetObject(bakery), object, ());
    TEST_EQUAL(cl.GetTypeForIndex(index), bakery, ());
    TEST_EQUAL(preferred(), bakery, ());
    TEST_GREATER(feature::GetDrawableScaleRange(bakery).first, range.first, ());
    TEST_EQUAL(drule::GetCurrentRules().GetBgColor(10), newColor, ());
  }

  classificator::ReloadDrawingRules();
  TEST_EQUAL(cl.GetObject(bakery), object, ());
  TEST_EQUAL(preferred(), cafe, ());
  TEST_EQUAL(feature::GetDrawableScaleRange(bakery), range, ());
  TEST_EQUAL(drule::GetCurrentRules().GetBgColor(10), background, ());
}
}  // namespace drawing_rules_reload_tests
