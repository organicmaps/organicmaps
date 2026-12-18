#include "map/place_page_info.hpp"

#include "map/bookmark_helpers.hpp"

#include "indexer/feature_utils.hpp"
#include "indexer/ftypes_matcher.hpp"
#include "indexer/road_shields_parser.hpp"

#include "platform/distance.hpp"
#include "platform/duration.hpp"
#include "platform/irish_grid_utils.hpp"
#include "platform/localization.hpp"
#include "platform/measurement_utils.hpp"
#include "platform/os_grid_utils.hpp"
#include "platform/preferred_languages.hpp"
#include "platform/settings.hpp"
#include "platform/utm_mgrs_utils.hpp"

#include "geometry/mercator.hpp"

#include "base/assert.hpp"

#include "3party/open-location-code/openlocationcode.h"

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace place_page
{
size_t BuildInfo::GetPreferredTrackIndex(std::vector<Track::TrackSelectionInfo> const & candidates) const
{
  auto const it = std::ranges::find_if(candidates, [this](auto const & c)
  {
    return c.m_trackId == kml::kTempRelationTrackId ? c.m_relationId == m_preferredRelationId
                                                    : c.m_trackId == m_preferredTrackId;
  });
  return it == candidates.end() ? 0 : static_cast<size_t>(it - candidates.begin());
}

namespace
{
// Each wrapper formats one coordinate system's value for the given point. Returns an empty string when
// the format has no value there (e.g. UTM/MGRS beyond their latitude limits, or a grid outside its
// region); the place page then hides the row rather than showing a literal "N/A".
std::string ValueDMS(ms::LatLon ll)
{
  return measurement_utils::FormatLatLonAsDMS(ll.m_lat, ll.m_lon, false /* withComma */, 2);
}
std::string ValueDecimal(ms::LatLon ll)
{
  return measurement_utils::FormatLatLon(ll.m_lat, ll.m_lon, true /* withComma */, 6);
}
std::string ValueOLC(ms::LatLon ll)
{
  return openlocationcode::Encode({ll.m_lat, ll.m_lon});
}
std::string ValueOsmLink(ms::LatLon ll)
{
  return measurement_utils::FormatOsmLink(ll.m_lat, ll.m_lon, 14);
}
std::string ValueUTM(ms::LatLon ll)
{
  return utm_mgrs_utils::FormatUTM(ll.m_lat, ll.m_lon);
}
std::string ValueMGRS(ms::LatLon ll)
{
  return utm_mgrs_utils::FormatMGRS(ll.m_lat, ll.m_lon, 5);
}
std::string ValueOSGB(ms::LatLon ll)
{
  return os_grid_utils::FormatOSGrid(ll.m_lat, ll.m_lon);
}
std::string ValueIrishGrid(ms::LatLon ll)
{
  return irish_grid_utils::FormatIrishGrid(ll.m_lat, ll.m_lon);
}
std::string ValueITM(ms::LatLon ll)
{
  return irish_grid_utils::FormatITM(ll.m_lat, ll.m_lon);
}

// One coordinate format's behaviour, declared in exactly one place. Adding a region format is one
// row here (plus its platform/ helper and a search matcher); see the header enum for the id rules.
struct Desc
{
  CoordinatesFormat m_id;
  char const * m_label;                  // nullptr => no label, value shown as-is
  std::string (*m_value)(ms::LatLon);    // empty => unavailable here (never "N/A")
  bool (*m_inRegion)(std::string_view);  // nullptr => available in every region
};

// Order == cycle/display order on every platform (the single source of order).
Desc const kDescs[] = {
    {CoordinatesFormat::LatLonDMS, nullptr, &ValueDMS, nullptr},
    {CoordinatesFormat::LatLonDecimal, nullptr, &ValueDecimal, nullptr},
    {CoordinatesFormat::OLCFull, nullptr, &ValueOLC, nullptr},
    {CoordinatesFormat::OSMLink, nullptr, &ValueOsmLink, nullptr},
    {CoordinatesFormat::UTM, "UTM", &ValueUTM, nullptr},
    {CoordinatesFormat::MGRS, "MGRS", &ValueMGRS, nullptr},
    {CoordinatesFormat::OSGB, "OSGB", &ValueOSGB, &os_grid_utils::IsOSGridRegion},
    {CoordinatesFormat::IrishGrid, "Irish Grid", &ValueIrishGrid, &irish_grid_utils::IsIrishGridRegion},
    {CoordinatesFormat::ITM, "ITM", &ValueITM, &irish_grid_utils::IsIrishGridRegion},
};

Desc const * Find(CoordinatesFormat format)
{
  for (auto const & d : kDescs)
    if (d.m_id == format)
      return &d;
  return nullptr;
}

// Region-gate, then format the value from an already-resolved descriptor; empty => unavailable here.
std::string FormatValue(Desc const & d, ms::LatLon ll, std::string_view regionId)
{
  if (d.m_inRegion && !d.m_inRegion(regionId))
    return {};
  return d.m_value(ll);
}
}  // namespace

std::vector<CoordinatesFormat> const & AllCoordinateFormats()
{
  static std::vector<CoordinatesFormat> const formats = []
  {
    std::vector<CoordinatesFormat> result;
    result.reserve(std::size(kDescs));
    for (auto const & d : kDescs)
      result.push_back(d.m_id);
    return result;
  }();
  return formats;
}

std::string FormatCoordinateValue(CoordinatesFormat format, ms::LatLon ll, std::string_view regionId)
{
  auto const * d = Find(format);
  return d ? FormatValue(*d, ll, regionId) : std::string{};
}

std::string FormatCoordinateDisplay(CoordinatesFormat format, ms::LatLon ll, std::string_view regionId)
{
  auto const * d = Find(format);
  if (!d)
    return {};
  auto const value = FormatValue(*d, ll, regionId);
  if (value.empty())
    return {};
  return d->m_label ? std::string(d->m_label) + ": " + value : value;
}

std::vector<CoordinateFormatEntry> GetAvailableCoordinateFormats(ms::LatLon ll, std::string_view regionId)
{
  std::vector<CoordinateFormatEntry> result;
  result.reserve(std::size(kDescs));
  for (auto const & d : kDescs)
  {
    auto value = FormatValue(d, ll, regionId);
    if (value.empty())
      continue;
    std::string display = d.m_label ? std::string(d.m_label) + ": " + value : value;
    result.push_back({d.m_id, std::move(display), std::move(value)});
  }
  return result;
}

namespace
{
// Index of the saved format in the available list, or 0 (the first available) when it does not apply
// here - the decimal formats always do, so the list is never empty and index 0 is always valid.
size_t EffectiveIndex(std::vector<CoordinateFormatEntry> const & entries, int savedId)
{
  for (size_t i = 0; i < entries.size(); ++i)
    if (static_cast<int>(entries[i].m_format) == savedId)
      return i;
  return 0;
}
}  // namespace

CoordinatesFormat EffectiveCoordinateFormat(std::vector<CoordinateFormatEntry> const & entries, int savedId)
{
  ASSERT(!entries.empty(), ());
  return entries[EffectiveIndex(entries, savedId)].m_format;
}

CoordinatesFormat NextCoordinateFormat(std::vector<CoordinateFormatEntry> const & entries, int savedId)
{
  ASSERT(!entries.empty(), ());
  return entries[(EffectiveIndex(entries, savedId) + 1) % entries.size()].m_format;
}

bool Info::IsBookmark() const
{
  return BookmarkManager::IsBookmarkCategory(m_markGroupId) && BookmarkManager::IsBookmark(m_bookmarkId);
}

bool Info::ShouldShowAddPlace() const
{
  auto const isPointOrBuilding = IsPointType() || IsBuilding();
  return !IsTrack() && !(IsFeature() && isPointOrBuilding);
}

void Info::SetFromFeatureType(FeatureType & ft)
{
  MapObject::SetFromFeatureType(ft);
  m_hasMetadata = true;

  feature::NameParamsOut out;
  auto const mwmInfo = GetID().m_mwmId.GetInfo();
  if (mwmInfo)
  {
    feature::NameParamsIn in(m_name.ToBuffer(), mwmInfo->GetRegionData(), languages::GetCurrentMapLanguage(),
                             true /* allowTranslit */);
    feature::GetPreferredNames(in, out);
  }

  bool emptyTitle = false;

  m_primaryFeatureName = out.GetPrimary();
  m_uiAddress = m_address;

  if (IsBookmark())
  {
    m_uiTitle = GetBookmarkName();

    std::string secondaryTitle;

    if (!m_customName.empty())
      secondaryTitle = m_customName;
    else if (!out.secondary.empty())
      secondaryTitle = out.secondary;
    else
      secondaryTitle = m_primaryFeatureName;

    if (m_uiTitle != secondaryTitle)
      m_uiSecondaryTitle = std::move(secondaryTitle);
  }
  else if (!m_primaryFeatureName.empty())
  {
    m_uiTitle = m_primaryFeatureName;
    m_uiSecondaryTitle = out.secondary;
  }
  else if (IsBuilding())
  {
    emptyTitle = m_address.empty();
    if (!emptyTitle)
      m_uiTitle = m_address;
    m_uiAddress.clear();  // already in main title
  }
  else
    emptyTitle = true;

  // Assign Feature's type if main title is empty.
  if (emptyTitle)
    m_uiTitle = GetLocalizedType();

  // Keep explicit names verbatim; a cleared name can retain an empty localized entry.
  auto const lRef = GetMetadata(feature::Metadata::FMD_LOCAL_REF);
  if (!lRef.empty() && (!IsBookmark() || kml::GetStringForExport(m_bookmarkData.m_customName).empty()))
  {
    if (IsPublicTransportStop())
      m_uiTitle.append(" (").append(lRef).append(")");
    else if (ftypes::IsSubwayEntranceChecker::Instance()(ft))
      m_uiTitle = std::string(lRef) + " (" + m_uiTitle + ")";
  }

  m_uiSubtitle = FormatSubtitle(IsFeature() /* withTypes */, !emptyTitle /* withMainType */);

  // apply to all types after checks
  m_isHotel = ftypes::IsHotelChecker::Instance()(ft);

  for (uint32_t id : ft.GetRelations())
  {
    auto rel = ft.ReadRelation(id);
    if (rel.IsPTRoute())
      m_routes.emplace_back(id, rel.GetRel());
  }

  base::SortUnique(m_routes, [](RouteRef const & l, RouteRef const & r)
  {
    if (l.m_iRef == r.m_iRef)
      return std::tie(l.m_ref, l.m_from, l.m_to) < std::tie(r.m_ref, r.m_from, r.m_to);
    return l.m_iRef < r.m_iRef;
  }, [](RouteRef const & l, RouteRef const & r) {
    return std::tie(l.m_ref, l.m_from, l.m_to) == std::tie(r.m_ref, r.m_from, r.m_to);
  });
}

Info::RouteRef::RouteRef(uint32_t relID, feature::RouteRelationBase const & rel)
  : m_ref(rel.GetRef())
  , m_from(rel.GetParam(feature::RouteRelationBase::FromIdx))
  , m_to(rel.GetParam(feature::RouteRelationBase::ToIdx))
  , m_iRef(0)
  , m_relID(relID)
  , m_type(rel.GetType())
  , m_color(rel.GetColor())
{
  if (!m_ref.empty())
  {
    // May be "S10" or "12A".
    /// @todo Sort by prefix if it is different (unlikely).
    auto it = base::FindIf(m_ref, &strings::IsASCIIDigit<char>);
    if (it != m_ref.end())
    {
      auto const [_, ec] = std::from_chars(std::to_address(it), std::to_address(m_ref.end()), m_iRef, 10);
      if (ec != std::errc())
        m_iRef = 0;
    }
  }
  else
  {
    if (auto name = rel.GetDefaultName(); !name.empty())
      m_ref = name;
  }

  // Set max _possible_ value to be placed at the end.
  if (m_iRef == 0)
    m_iRef = 1000000;
}

void Info::SetMercator(m2::PointD const & mercator)
{
  m_mercator = mercator;
  m_buildInfo.m_mercator = mercator;
}

void Info::SetTrackCandidates(std::vector<Track::TrackSelectionInfo> candidates)
{
  if (candidates.size() > 1)
    m_trackSelectionCandidates = std::move(candidates);
  else
    m_trackSelectionCandidates.clear();
}

std::string Info::FormatSubtitle(bool withTypes, bool withMainType) const
{
  std::string result;
  auto const append = [&result](std::string_view sv)
  {
    if (!result.empty())
      result += feature::kFieldsSeparator;
    result += sv;
  };

  if (!withTypes)
    return result;

  // Types
  append(GetLocalizedAllTypes(withMainType));

  // Flats.
  auto const flats = GetMetadata(feature::Metadata::FMD_FLATS);
  if (!flats.empty())
    append(flats);

  // Cuisines.
  for (auto const & cuisine : GetLocalizedCuisines())
    append(cuisine);

  // Recycling types.
  for (auto const & recycling : GetLocalizedRecyclingTypes())
    append(recycling);

  // Airport IATA code.
  auto const iata = GetMetadata(feature::Metadata::FMD_AIRPORT_IATA);
  if (!iata.empty())
    append(iata);

  // Road numbers/ids.
  auto const roadShields = FormatRoadShields();
  if (!roadShields.empty())
    append(roadShields);

  // Stars.
  auto const stars = feature::FormatStars(GetStars());
  if (!stars.empty())
    append(stars);

  // Operator.
  auto const op = GetMetadata(feature::Metadata::FMD_OPERATOR);
  if (!op.empty())
    append(op);

  // Brand.
  auto const brand = GetMetadata(feature::Metadata::FMD_BRAND);
  if (!brand.empty() && brand != op)
  {
    /// @todo May not work as expected because we store raw value from OSM,
    /// while current localizations assume to have some string ids (like "mcdonalds").
    auto const locBrand = platform::GetLocalizedBrandName(std::string(brand));

    // Do not duplicate for commonly used titles like McDonald's, Starbucks, etc.
    if (locBrand != m_uiTitle && locBrand != m_uiSecondaryTitle)
      append(locBrand);
  }

  // Elevation.
  auto const eleStr = feature::FormatElevation(GetMetadata(MetadataID::FMD_ELE));
  if (!eleStr.empty())
    append(eleStr);

  // ATM
  if (HasAtm())
    append(feature::kAtmSymbol);

  // Internet.
  if (HasWifi())
    append(feature::kWifiSymbol);

  // Toilets.
  if (HasToilets())
    append(feature::kToiletsSymbol);

  // Drinking Water
  auto const drinkingWater = feature::FormatDrinkingWater(GetTypes());
  if (!drinkingWater.empty())
    append(drinkingWater);

  // Wheelchair
  if (feature::GetWheelchairType(m_types) == ftraits::WheelchairAvailability::Yes)
    append(feature::kWheelchairSymbol);

  // Fee.
  auto const fee = GetLocalizedFeeType();
  if (!fee.empty())
    append(fee);

  // Debug types
  bool debugAllTypesSetting = false;
  settings::TryGet(kDebugAllTypesSetting, debugAllTypesSetting);
  if (debugAllTypesSetting)
    append(GetAllReadableTypes());

  return result;
}

std::string Info::GetBookmarkName()
{
  std::string bookmarkName;

  auto const mwmInfo = GetID().m_mwmId.GetInfo();
  if (mwmInfo)
  {
    bookmarkName = GetPreferredBookmarkStr(m_bookmarkData.m_customName, mwmInfo->GetRegionData());
    if (bookmarkName.empty())
      bookmarkName = GetPreferredBookmarkStr(m_bookmarkData.m_name, mwmInfo->GetRegionData());
  }

  if (bookmarkName.empty())
    bookmarkName = GetPreferredBookmarkName(m_bookmarkData);

  return bookmarkName;
}

void Info::SetTitlesForBookmark()
{
  m_uiTitle = GetBookmarkName();

  std::vector<std::string> subtitle;
  if (!m_bookmarkData.m_featureTypes.empty())
    subtitle.push_back(GetLocalizedFeatureType(m_bookmarkData.m_featureTypes));
  m_uiSubtitle = strings::JoinStrings(subtitle, feature::kFieldsSeparator);
}

void Info::SetCustomName(std::string const & name)
{
  if (IsBookmark())
    SetTitlesForBookmark();
  else
    m_uiTitle = name;

  m_customName = name;
}

void Info::SetTitlesForTrack(Track const & track)
{
  m_uiTitle = track.GetName();

  std::vector<std::string> statistics;
  auto const length = track.GetLengthMeters();
  auto const duration = track.GetDurationInSeconds();
  statistics.push_back(platform::Distance::CreateFormatted(length).ToString());
  if (duration > 0)
    statistics.push_back(platform::Duration(duration).GetPlatformLocalizedString());
  m_uiTrackStatistics = strings::JoinStrings(statistics, feature::kFieldsSeparator);
}

void Info::SetCustomNames(std::string const & title, std::string const & subtitle)
{
  m_uiTitle = title;
  m_uiSubtitle = subtitle;
  m_customName = title;
}

void Info::SetCustomNameWithCoordinates(m2::PointD const & mercator, std::string const & name)
{
  if (IsBookmark())
  {
    SetTitlesForBookmark();
  }
  else
  {
    m_uiTitle = name;
    m_uiSubtitle = measurement_utils::FormatLatLon(mercator::YToLat(mercator.y), mercator::XToLon(mercator.x),
                                                   true /* withComma */);
  }
  m_customName = name;
}

void Info::SetFromBookmarkProperties(kml::Properties const & p)
{
  if (auto const hours = p.find("hours"); hours != p.end() && !hours->second.empty())
    m_metadata.Set(feature::Metadata::EType::FMD_OPEN_HOURS, hours->second);
  if (auto const phone = p.find("phone"); phone != p.end() && !phone->second.empty())
    m_metadata.Set(feature::Metadata::EType::FMD_PHONE_NUMBER, phone->second);
  if (auto const email = p.find("email"); email != p.end() && !email->second.empty())
    m_metadata.Set(feature::Metadata::EType::FMD_EMAIL, email->second);
  if (auto const url = p.find("url"); url != p.end() && !url->second.empty())
    m_metadata.Set(feature::Metadata::EType::FMD_WEBSITE, url->second);
  m_hasMetadata = true;
}

void Info::SetBookmarkId(kml::MarkId bookmarkId)
{
  m_bookmarkId = bookmarkId;
  m_uiSubtitle = FormatSubtitle(IsFeature() /* withTypes */, IsFeature() /* withMainType */);
}

bool Info::ShouldShowEditPlace() const
{
  // TODO(mgsergio): Does IsFeature() imply !IsMyPosition()?
  return !IsMyPosition() && IsFeature();
}

kml::BookmarkData Info::MakeBookmarkData() const
{
  kml::BookmarkData data;
  auto & bookmarkName = data.m_name;
  if (IsFeature())
  {
    SaveFeatureTypes(GetTypes(), data);
    m_name.ForEach([&bookmarkName](int8_t langCode, std::string_view localName)
    {
      if (!localName.empty())
        bookmarkName[langCode] = localName;
    });

    if (bookmarkName.empty() && IsBuilding() && !m_address.empty())
      kml::SetDefaultStr(bookmarkName, m_address);
  }
  else if (!m_uiTitle.empty())
  {
    if (IsMyPosition())
      kml::SetDefaultStr(bookmarkName, platform::GetLocalizedMyPositionBookmarkName());
    else
      kml::SetDefaultStr(bookmarkName, m_uiTitle);
  }

  // Keep link labels separate so the original feature names remain searchable.
  if (!m_customName.empty() && !IsMyPosition())
    kml::SetDefaultStr(data.m_customName, m_customName);

  return data;
}

std::string Info::GetFormattedCoordinate(CoordinatesFormat format) const
{
  return FormatCoordinateDisplay(format, GetLatLon(), GetCountryId());
}

std::string Info::GetFormattedTerrainElevation() const
{
  return m_terrainElevation ? platform::Distance::FormatAltitude(*m_terrainElevation) : std::string{};
}

std::string Info::GetPreviewSubtitle() const
{
  // The OSM elevation is already in the subtitle and has priority.
  if (!m_terrainElevation || !GetMetadata(MetadataID::FMD_ELE).empty())
    return m_uiSubtitle;

  auto subtitle = m_uiSubtitle;
  if (!subtitle.empty())
    subtitle += feature::kFieldsSeparator;
  return subtitle.append(feature::FormatElevation(*m_terrainElevation));
}

void Info::SetRoadType(RoadWarningMarkType type, std::string const & localizedType, std::string const & distance)
{
  m_roadType = type;
  m_uiTitle = localizedType;
  m_uiSubtitle = distance;
}

void Info::SetRoadType(FeatureType & ft, RoadWarningMarkType type, std::string const & localizedType,
                       std::string const & distance)
{
  auto const addTitle = [this](std::string && str)
  {
    if (!m_uiTitle.empty())
    {
      m_uiTitle += feature::kFieldsSeparator;
      m_uiTitle += str;
    }
    else
      m_uiTitle = std::move(str);
  };

  auto const addSubtitle = [this](std::string_view sv)
  {
    if (!m_uiSubtitle.empty())
      m_uiSubtitle += feature::kFieldsSeparator;
    m_uiSubtitle += sv;
  };

  CHECK_NOT_EQUAL(type, RoadWarningMarkType::Count, ());
  m_roadType = type;

  std::vector<std::string> subtitle;
  if (type == RoadWarningMarkType::Toll)
  {
    std::vector<std::string> title;
    for (auto const & shield : ftypes::GetRoadShields(ft))
    {
      auto name = shield.m_name;
      if (!shield.m_additionalText.empty())
        name += " " + shield.m_additionalText;
      addTitle(std::move(name));
    }

    if (m_uiTitle.empty())
      m_uiTitle = m_primaryFeatureName;

    if (m_uiTitle.empty())
      m_uiTitle = localizedType;
    else
      addSubtitle(localizedType);
    addSubtitle(distance);
  }
  else if (type == RoadWarningMarkType::Ferry)
  {
    m_uiTitle = m_primaryFeatureName;
    addSubtitle(localizedType);

    auto const operatorName = GetMetadata(feature::Metadata::FMD_OPERATOR);
    if (!operatorName.empty())
      addSubtitle(operatorName);
  }
  else
  {
    m_uiTitle = localizedType;
    // Point warnings (gate/lift_gate) carry no span length.
    if (!distance.empty())
      addSubtitle(distance);
  }
}

}  // namespace place_page
