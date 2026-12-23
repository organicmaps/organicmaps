#pragma once

#include "opening_hours/opening_hours.hpp"

#include "routing/road_point.hpp"
#include "routing/route_weight.hpp"

#include "coding/sparse_vector.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "3party/skarupke/flat_hash_map.hpp"
#include "3party/succinct/rs_bit_vector.hpp"

namespace routing
{
// This class provides information about road access classes.
// One instance of RoadAccess holds information about one
// mwm and one router type (also known as VehicleType).
class RoadAccess final
{
public:
  // The road access types are selected by analyzing the most
  // popular tags used when mapping roads in OSM.
  enum class Type : uint8_t
  {
    // Moving through the road is prohibited.
    No,

    // General public access is not allowed. Access is granted with individual permission only.
    Private,

    // No pass through the road is allowed; however, it can
    // be used if it is close enough to the destination point
    // of the route.
    Destination,

    // No restrictions, as in "access=yes".
    Yes,

    // The number of different road types.
    Count,

    /// @name Generator only, not serialized options.
    /// @{
    // https://github.com/organicmaps/organicmaps/issues/2600
    // Open only to people who have obtained a permit granting them access, but permit is ordinarily granted.
    Permit,
    // https://github.com/organicmaps/organicmaps/issues/4442
    // locked=yes, will be transformed into Private.
    Locked,
    /// @}
  };

  enum class Confidence
  {
    Maybe,
    Sure
  };

  class Conditional
  {
  public:
    struct Access
    {
      Access(RoadAccess::Type type, osmoh::OpeningHours && openingHours)
        : m_type(type)
        , m_openingHours(std::move(openingHours))
      {}

      bool operator==(Access const & rhs) const { return m_type == rhs.m_type && m_openingHours == rhs.m_openingHours; }

      RoadAccess::Type m_type = RoadAccess::Type::Count;
      osmoh::OpeningHours m_openingHours;
    };

    Conditional() = default;

    void Insert(RoadAccess::Type type, osmoh::OpeningHours && openingHours)
    {
      m_accesses.emplace_back(type, std::move(openingHours));
    }

    size_t Size() const { return m_accesses.size(); }
    bool IsEmpty() const { return m_accesses.empty(); }
    std::vector<Access> const & GetAccesses() const { return m_accesses; }

    bool operator==(Conditional const & rhs) const { return m_accesses == rhs.m_accesses; }
    bool operator!=(Conditional const & rhs) const { return !(*this == rhs); }

  private:
    std::vector<Access> m_accesses;
  };

  /// Access types without conditions, the keys are unique.
  using Ways = std::vector<std::pair<uint32_t, Type>>;
  using Points = std::vector<std::pair<RoadPoint, Type>>;

  using WayToAccessConditional = ska::flat_hash_map<uint32_t, Conditional>;
  using PointToAccessConditional = ska::flat_hash_map<RoadPoint, Conditional, RoadPoint::Hash>;

  RoadAccess();

  /// Sorted by keys, made from the bits below for serialization and tests.
  /// @{
  Ways GetWayToAccess() const;
  Points GetPointToAccess() const;
  /// @}

  WayToAccessConditional const & GetWayToAccessConditional() const { return m_wayToAccessConditional; }

  PointToAccessConditional const & GetPointToAccessConditional() const { return m_pointToAccessConditional; }

  std::pair<Type, Confidence> GetAccess(uint32_t featureId, RouteWeight const & weightToFeature) const;
  std::pair<Type, Confidence> GetAccess(RoadPoint const & point, RouteWeight const & weightToPoint) const;

  std::pair<Type, Confidence> GetAccessWithoutConditional(uint32_t featureId) const;
  std::pair<Type, Confidence> GetAccessWithoutConditional(RoadPoint const & point) const;

  void SetAccess(Ways const & ways, Points points)
  {
    SetWays(ways);
    SetPoints(std::move(points));
  }

  /// @param[in] ways A container of (feature id, type) pairs in any order, the ids are unique.
  template <class Items>
  void SetWays(Items const & ways)
  {
    m_ways = coding::SparseVector<Type>::FromPairs(ways);
  }

  void SetPoints(Points points);

  void SetAccessConditional(WayToAccessConditional && wayAccess, PointToAccessConditional && pointAccess)
  {
    m_wayToAccessConditional = std::move(wayAccess);
    m_pointToAccessConditional = std::move(pointAccess);
  }

  bool operator==(RoadAccess const & rhs) const;

  template <typename T>
  void SetCurrentTimeGetter(T && getter)
  {
    m_currentTimeGetter = std::forward<T>(getter);
  }

private:
  // When we check access:conditional, we check such interval in fact:
  // is access:conditional is open at: curTime - |kConfidenceIntervalSeconds| / 2
  // is access:conditional is open at: curTime + |kConfidenceIntervalSeconds| / 2
  // If at both ends access:conditional is open we say, we are sure that this access:conditional is open,
  // if only one is open, we say access:conditional is maybe open.
  inline static time_t constexpr kConfidenceIntervalSeconds = 2 * 3600;  // 2 hours

  static std::optional<Confidence> GetConfidenceForAccessConditional(time_t momentInTime,
                                                                     osmoh::OpeningHours const & openingHours);

  std::pair<Type, Confidence> GetAccess(uint32_t featureId, double weight) const;
  std::pair<Type, Confidence> GetAccess(RoadPoint const & point, double weight) const;

  std::function<time_t()> m_currentTimeGetter;

  // Most of roads and points have no access type, so a lookup is a bit of a feature id.
  // The types of the ways by feature ids.
  coding::SparseVector<Type> m_ways;
  // A feature with such points has a bit, its rank gives the range of the points sorted by a point id.
  succinct::rs_bit_vector m_pointFeatures;
  std::vector<uint32_t> m_pointOffsets;
  std::vector<uint32_t> m_pointIds;
  std::vector<Type> m_pointTypes;

  WayToAccessConditional m_wayToAccessConditional;
  PointToAccessConditional m_pointToAccessConditional;
};

time_t GetCurrentTimestamp();

std::string ToString(RoadAccess::Type type);
void FromString(std::string_view s, RoadAccess::Type & result);

std::string DebugPrint(RoadAccess::Confidence confidence);
std::string DebugPrint(RoadAccess::Conditional const & conditional);
std::string DebugPrint(RoadAccess::Type type);
std::string DebugPrint(RoadAccess const & r);
}  // namespace routing
