#include "testing/testing.hpp"

#include "map/framework.hpp"

#include "routing/ruler_router.hpp"

#include "indexer/map_style.hpp"

#include "storage/routing_helpers.hpp"

#include "base/scope_guard.hpp"

namespace map_style_resolve_tests
{
// Framework wiring for ResolveMapStyleForMode(): it feeds the live night mode and outdoors flag into
// the pure SelectMapStyleFamily/GetMapStyleForFamily (unit-tested in indexer_tests). With no active
// route it picks the base family at the stored darkness. The Vehicle-while-following branch needs a
// calculated route and is not exercised here.
UNIT_TEST(Framework_ResolveMapStyleForMode_BaseFamilies)
{
  Framework framework(FrameworkParams(false /* m_enableDiffs */));
  TEST(!framework.GetRoutingManager().IsRoutingFollowing(), ("No active route at construction"));

  Framework::SaveOutdoorsEnabled(false);
  framework.SetNightMode(false);
  TEST_EQUAL(framework.ResolveMapStyleForMode(), MapStyleDefaultLight, ());
  framework.SetNightMode(true);
  TEST_EQUAL(framework.ResolveMapStyleForMode(), MapStyleDefaultDark, ());

  Framework::SaveOutdoorsEnabled(true);
  framework.SetNightMode(false);
  TEST_EQUAL(framework.ResolveMapStyleForMode(), MapStyleOutdoorsLight, ());
  framework.SetNightMode(true);
  TEST_EQUAL(framework.ResolveMapStyleForMode(), MapStyleOutdoorsDark, ());

  Framework::SaveOutdoorsEnabled(false);  // Restore the global default for other tests.
}

// A direct style change (debug commands, SDK MapStyle.set/mark) must keep m_nightMode in sync, so a
// subsequent routing/outdoors resolve does not reverse the user's darkness.
UNIT_TEST(Framework_MarkMapStyleSyncsNightMode)
{
  Framework framework(FrameworkParams(false /* m_enableDiffs */));
  Framework::SaveOutdoorsEnabled(false);

  framework.SetNightMode(false);
  framework.MarkMapStyle(MapStyleDefaultDark);  // Direct dark style while the night mode was light.
  TEST_EQUAL(framework.ResolveMapStyleForMode(), MapStyleDefaultDark, ("resolve must keep the darkness"));

  framework.MarkMapStyle(MapStyleDefaultLight);
  TEST_EQUAL(framework.ResolveMapStyleForMode(), MapStyleDefaultLight, ());

  framework.MarkMapStyle(kDefaultMapStyle);  // Restore for other tests.
}
UNIT_TEST(Framework_AppliesVehicleStyleWhileFollowing)
{
  Framework framework(FrameworkParams(false /* m_enableDiffs */), false /* loadMaps */);
  auto & manager = framework.GetRoutingManager();
  manager.Init(routing::CreateNumMwmIds(framework.GetStorage()));
  auto const previousRouter = manager.GetRouter();
  auto const previousStyle = framework.GetMapStyle();
  auto const previousOutdoors = Framework::LoadOutdoorsEnabled();
  SCOPE_GUARD(restoreStyle, [&]
  {
    manager.SetRouter(previousRouter);
    Framework::SaveOutdoorsEnabled(previousOutdoors);
    framework.MarkMapStyle(previousStyle);
  });

  manager.SetRouter(routing::RouterType::Vehicle);
  TEST_EQUAL(manager.GetRenderRouterType(), routing::RouterType::Vehicle, ());
  Framework::SaveOutdoorsEnabled(true);
  framework.ApplyMapStyleForMode(true);
  TEST_EQUAL(framework.GetMapStyle(), MapStyleOutdoorsDark, ());

  routing::RulerRouter ruler;
  routing::RoutesResult result;
  routing::Checkpoints const checkpoints({1, 2}, {3, 4});
  auto const code =
      static_cast<routing::IRouter &>(ruler).CalculateRoute(checkpoints, {}, false /* adjust */, false, {}, result);
  TEST_EQUAL(code, routing::RouterResultCode::NoError, ());
  auto & session = manager.RoutingSession();
  session.AssignRouteForTesting(routing::Route(result.GetActive()), code);
  TEST(session.EnableFollowMode(), ());
  TEST_EQUAL(framework.GetMapStyle(), MapStyleVehicleDark, ());
  TEST(session.DisableFollowMode(), ());
  TEST_EQUAL(framework.GetMapStyle(), MapStyleOutdoorsDark, ());
}
}  // namespace map_style_resolve_tests
