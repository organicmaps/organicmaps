#include "testing/testing.hpp"

#include "map/api_mark_point.hpp"
#include "map/framework.hpp"

#include "drape_frontend/drape_frontend_tests/visual_params_fixture.hpp"

#include "geometry/mercator.hpp"

#include <string>

namespace api_mark_tests
{
using df::test_support::VisualParamsFixture;

// Returns the single API mark parsed from an om:// deep link. ExecuteMapApiRequest()
// materializes the marks described by the URL into the API user-mark group.
ApiMarkPoint const * CreateSingleApiMark(Framework & fm, std::string const & url)
{
  TEST_EQUAL(fm.ParseAndSetApiURL(url), url_scheme::ParsedMapApi::UrlType::Map, (url));
  fm.ExecuteMapApiRequest();
  auto const & ids = fm.GetBookmarkManager().GetUserMarkIds(UserMark::Type::API);
  TEST_EQUAL(ids.size(), 1, (url));
  return fm.GetBookmarkManager().GetMark<ApiMarkPoint>(*ids.begin());
}

// The per-point "id" and the global "backurl" are independent API inputs: a request may
// carry either, both, or neither. FillApiMarkInfo() copies the mark's GetApiID() and
// GenerateApiBackUrl() into place_page::Info::GetApiId()/GetApiUrl() respectively -- the
// two values the place page surfaces, with the id returned to the caller (Android
// EXTRA_POINT_ID). This pins down that the id is surfaced independently of the back URL.
UNIT_TEST(ApiPoint_PointIdIsIndependentOfBackUrl)
{
  Framework fm(FrameworkParams(false /* m_enableDiffs */));

  // id without backurl: id present, back URL empty.
  {
    auto const * mark = CreateSingleApiMark(fm, "om://map?ll=1,2&id=foo");
    TEST_EQUAL(mark->GetApiID(), "foo", ());
    TEST(fm.GenerateApiBackUrl(*mark).empty(), ("No backurl -> empty back URL, id still present"));
  }

  // backurl without id: a back URL but no point id to echo back.
  {
    auto const * mark = CreateSingleApiMark(fm, "om://map?ll=1,2&backurl=testapp");
    TEST(mark->GetApiID().empty(), ("No id -> empty point id"));
    TEST(!fm.GenerateApiBackUrl(*mark).empty(), ());
  }

  // Both present: the point id and the back URL are distinct, separately surfaced fields.
  {
    auto const * mark = CreateSingleApiMark(fm, "om://map?ll=1,2&id=foo&backurl=testapp");
    TEST_EQUAL(mark->GetApiID(), "foo", ());
    TEST_NOT_EQUAL(mark->GetApiID(), fm.GenerateApiBackUrl(*mark), ("point id and back URL are distinct"));
  }
}

UNIT_TEST(ApiPoint_VisiblePinHasAccessibleText)
{
  Framework fm(FrameworkParams(false /* m_enableDiffs */));
  auto const * mark = CreateSingleApiMark(fm, "om://map?ll=1,2&n=Meetingpoint");
  TEST(mark->HasAccessibilitySymbolBounds(), ());
  TEST(fm.IsAccessibleMapObjectCurrent({}, mark->GetId(), kml::kInvalidTrackId, 10), ());
  auto const [title, subtitle] = fm.GetAccessibleUserMarkText(mark->GetId());
  TEST_EQUAL(title, "Meetingpoint", ());
}

UNIT_CLASS_TEST(VisualParamsFixture, AccessibleMapObject_ActivatesFocusedObjectBesideApiPin)
{
  Framework framework({}, false /* loadMaps */);
  auto const country = platform::LocalCountryFile::MakeForTesting("minsk-pass");
  TEST_EQUAL(framework.RegisterMap(country).second, MwmSet::RegResult::Success, ());

  auto const poi = mercator::FromLatLon(53.89395, 27.567365);
  auto const featureId = framework.GetFeatureAtPoint(poi);
  TEST(featureId.IsValid(), ());
  auto const markId = CreateSingleApiMark(framework, "om://map?ll=53.893951,27.567365&id=apipin")->GetId();
  constexpr int kZoom = 17;
  auto const noMark = kml::kInvalidMarkId;
  auto const noTrack = kml::kInvalidTrackId;

  place_page::BuildInfo const tap(
      df::TapInfo{poi, false /* isLong */, false /* isMyPositionTapped */, featureId, noMark});
  framework.BuildAndSetPlacePageInfo(tap);
  TEST_EQUAL(framework.GetCurrentPlacePageInfo().GetApiId(), "apipin", ());

  TEST(framework.ActivateAccessibleMapObject(featureId, noMark, noTrack, poi, kZoom), ());
  TEST_EQUAL(framework.GetCurrentPlacePageInfo().GetID(), featureId, ());
  TEST(framework.GetCurrentPlacePageInfo().GetApiId().empty(), ());

  TEST(framework.ActivateAccessibleMapObject({}, markId, noTrack, poi, kZoom), ());
  TEST_EQUAL(framework.GetCurrentPlacePageInfo().GetApiId(), "apipin", ());

  auto const currentPosition = mercator::FromLatLon(53.89396, 27.567365);
  auto & bookmarks = framework.GetBookmarkManager();
  bookmarks.MyPositionMark().SetUserPosition(currentPosition, true);
  TEST(framework.ActivateAccessibleMapObject({}, noMark, noTrack, poi, kZoom), ());
  TEST(framework.GetCurrentPlacePageInfo().IsMyPosition(), ());
  TEST_EQUAL(framework.GetCurrentPlacePageInfo().GetMercator(), currentPosition, ());

  bookmarks.MyPositionMark().SetUserPosition({}, false);
  bookmarks.GetEditSession().DeleteUserMark(markId);
  TEST(!framework.ActivateAccessibleMapObject({}, noMark, noTrack, poi, kZoom), ());
  TEST(!framework.ActivateAccessibleMapObject({}, markId, noTrack, poi, kZoom), ());
}

UNIT_TEST(AccessibleMapObject_DeregisteredFeatureIsNotMyPosition)
{
  Framework framework({}, false /* loadMaps */);
  framework.GetBookmarkManager().MyPositionMark().SetUserPosition({1, 2}, true);
  FeatureID const expiredFeature(MwmSet::MwmId(std::make_shared<MwmInfo>()), 7);

  TEST(framework.IsAccessibleMapObjectCurrent({}, kml::kInvalidMarkId, kml::kInvalidTrackId, 10), ());
  TEST(!framework.IsAccessibleMapObjectCurrent(expiredFeature, kml::kInvalidMarkId, kml::kInvalidTrackId, 10), ());
  TEST(!framework.ActivateAccessibleMapObject(expiredFeature, kml::kInvalidMarkId, kml::kInvalidTrackId, {}, 10), ());
}
}  // namespace api_mark_tests
