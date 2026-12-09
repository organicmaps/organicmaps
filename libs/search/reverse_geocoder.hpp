#pragma once

#include "indexer/feature_decl.hpp"
#include "indexer/house_to_street_iface.hpp"

#include "storage/storage_defines.hpp"

#include "coding/string_utf8_multilang.hpp"

#include <optional>
#include <string>
#include <vector>

class FeatureType;
class DataSource;

namespace storage
{
class CountryInfoGetter;
}  // namespace storage

namespace osm
{
class Editor;
}  // namespace osm

namespace ftypes
{
class IsAddressInterpolChecker;
class IsStreetOrSquareChecker;
class IsLocalityChecker;
class IsSuburbChecker;
}  // namespace ftypes

namespace search
{
class MwmContextBase;
class MwmContext;
class CityFinder;
class RegionInfoGetter;

/// @note Thread-safe.
class ReverseGeocoderBase
{
protected:
  struct Object
  {
    FeatureID m_id;
    double m_distanceMeters;
    /// Readable (localized) name.
    std::string m_name;

    Object() : m_distanceMeters(-1.0) {}
    Object(FeatureID const & id, double dist, std::string_view name) : m_id(id), m_distanceMeters(dist), m_name(name) {}

    inline bool IsValid() const { return m_id.IsValid(); }
  };

  friend std::string DebugPrint(Object const & obj);

public:
  ftypes::IsAddressInterpolChecker const & m_isAddressInterpol;
  ftypes::IsStreetOrSquareChecker const & m_isStreetOrSquare;
  ftypes::IsLocalityChecker const & m_isLocality;
  ftypes::IsSuburbChecker const & m_isSuburb;

  /// All "Nearby" functions work in this lookup radius.
  static int constexpr kLookupRadiusM = 500;

  ReverseGeocoderBase();

  struct Street : public Object
  {
    StringUtf8Multilang m_multilangName;

    std::string_view GetDefaultName() const
    {
      auto const res = m_multilangName.GetDefaultString();
      return res.empty() ? m_name : res;
    }

    Street() = default;
    Street(FeatureID const & id, double dist, std::string_view name, StringUtf8Multilang const & multilangName)
      : Object(id, dist, name)
      , m_multilangName(multilangName)
    {}
  };
  using Place = Street;

  /// @return Sorted by distance streets/places vector.
  /// @{
  std::vector<Street> GetNearbyStreets(search::MwmContextBase & context, m2::PointD const & center,
                                       double radiusM = kLookupRadiusM) const;
  std::vector<Place> GetNearbyPlaces(search::MwmContextBase & context, m2::PointD const & center, double radiusM) const;
  /// @}
};

/// @note Not thread-safe in general.
class ReverseGeocoder : public ReverseGeocoderBase
{
  DataSource const & m_dataSource;
  osm::Editor const & m_editor;

public:
  explicit ReverseGeocoder(DataSource const & dataSource);

  struct Building : public Object
  {
    m2::PointD m_center;
    std::string m_postcode;

    // To investigate possible errors.
    // There are no houses in (0, 0) coordinates.
    Building() : m_center(0, 0) {}

    Building(FeatureID const & id, double dist, std::string const & number, m2::PointD const & center,
             std::string_view postcode)
      : Object(id, dist, number)
      , m_center(center)
      , m_postcode(postcode)
    {}
  };

  // Following methods join only non-empty arguments in order with commas.
  static std::string Join(std::string const & s) { return s; }

  template <typename... Args>
  static std::string Join(std::string const & s, Args &&... args)
  {
    auto tail = Join(std::forward<Args>(args)...);
    if (s.empty())
      return tail;
    if (tail.empty())
      return s;
    return s + ", " + tail;
  }

  struct Address
  {
    Building m_building;
    Street m_street;

    std::string const & GetHouseNumber() const { return m_building.m_name; }
    /// @return Default (NOT localized) street name.
    std::string_view GetStreetName() const { return m_street.GetDefaultName(); }
    double GetDistance() const { return m_building.m_distanceMeters; }
    bool IsValid() const { return m_building.IsValid() && m_street.IsValid(); }
    bool IsAddressLikeUS() const;

    std::string FormatAddress() const;
    std::string FormatStreetHN(std::string const & street) const;
  };

  struct RegionAddress
  {
    // CountryId is set in case when FeatureID is not found or belongs to World.wmw
    // and we can't get country name from it.
    storage::CountryId m_countryId;
    FeatureID m_featureId;

    bool IsValid() const;
    std::string GetCountryName() const;
    bool operator==(RegionAddress const & rhs) const;
    bool operator!=(RegionAddress const & rhs) const;
    bool operator<(RegionAddress const & rhs) const;
  };

  friend std::string DebugPrint(Address const & addr);

  /// Returns a feature id of street from |streets| whose name best matches |keyName|
  /// or empty value if the match was not found.
  static std::optional<uint32_t> GetMatchedStreetIndex(std::string_view keyName, std::vector<Street> const & streets);

  /// @return Sorted by distance streets/places vector.
  /// @{
  std::vector<Street> GetNearbyStreets(MwmSet::MwmId const & id, m2::PointD const & center) const;
  std::vector<Street> GetNearbyStreets(FeatureType & ft) const;
  /// @}

  /// @return Default (NOT localized) Feature's street name.
  /// @{
  /// Empty string when there is no street the Feature belongs to.
  std::string GetFeatureStreetName(FeatureType & ft) const;
  /// Same with GetFeatureStreetName but gets street from mwm only (not editor).
  std::string GetOriginalFeatureStreetName(FeatureID const & fid) const;
  /// @}

  /// For |houseId| with street information sets |streetId| to FeatureID of street corresponding to
  /// |houseId| and returns true. Returs false otherwise.
  bool GetOriginalStreetByHouse(FeatureType & house, FeatureID & streetId) const;

  /// @return The nearest exact address where building has house number and valid street match.
  void GetNearbyAddress(m2::PointD const & center, Address & addr) const;

  /// @param[in]  placeAsStreet Use house->place index same as streets to define address.
  /// Looks like it should be always true, but keep a param for now.
  /// @{
  /// @param[out] addr  The nearest exact address where building is at most |maxDistanceM| far from |center|,
  /// has house number and valid street (place) match.
  void GetNearbyAddress(m2::PointD const & center, double maxDistanceM, Address & addr,
                        bool placeAsStreet = false) const;
  /// @param[out] addr  The exact address of a feature.
  /// @returns false if  can't extruct address or ft have no house number.
  bool GetExactAddress(FeatureType & ft, Address & addr, bool placeAsStreet = false) const;
  /// @}

  bool GetExactAddress(FeatureID const & fid, Address & addr) const;

  bool GetFeatureAddress(FeatureType & ft, Address & addr) const;

  /// Returns the nearest region address where mwm or exact city is known.
  static RegionAddress GetNearbyRegionAddress(m2::PointD const & center, storage::CountryInfoGetter const & infoGetter,
                                              CityFinder & cityFinder);
  std::string GetLocalizedRegionAddress(RegionAddress const & addr, RegionInfoGetter const & nameGetter) const;

private:
  /// Helper class to incapsulate house 2 street table reloading.
  class HouseTable
  {
  public:
    explicit HouseTable(DataSource const & dataSource, bool placeAsStreet = false)
      : m_dataSource(dataSource)
      , m_placeAsStreet(placeAsStreet)
    {}
    std::optional<HouseToStreetTable::Result> Get(FeatureID const & fid);

  private:
    DataSource const & m_dataSource;
    MwmSet::MwmHandle m_handle;
    bool m_placeAsStreet;
  };

  /// Ignores changes from editor if |ignoreEdits| is true.
  bool GetSavedAddress(HouseTable & table, Building const & bld, bool ignoreEdits, Address & addr) const;

  /// @return The house number of a feature, the range "1701-1799" of an interpolation line.
  std::string GetHouseNumber(FeatureType & ft) const;

  /// Get sorted by distance objects (not only building, but any address-like object) vector with valid house number.
  void GetNearbyHNObjects(m2::PointD const & center, double maxDistanceM, std::vector<Building> & buildings) const;

  static Building FromFeature(FeatureType & ft, double distMeters);
};

}  // namespace search
