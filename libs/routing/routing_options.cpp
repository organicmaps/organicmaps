#include "routing/routing_options.hpp"

#include "routing/router.hpp"

#include "platform/settings.hpp"

#include "indexer/classificator.hpp"

#include "base/assert.hpp"

#include <cmath>
#include <sstream>

namespace routing
{
// RoutingOptions -------------------------------------------------------------------------------------

std::string_view constexpr kRouteOptimizationEnabledKey = "RouteOptimizationEnabled";
std::string_view constexpr kRoutingMaxSpeedKMpHKey = "RoutingMaxSpeedKMpH";

namespace
{
std::string_view SettingsKey(VehicleType vehicleType)
{
  switch (vehicleType)
  {
  case VehicleType::Car: return "avoid_routing_options_car";
  case VehicleType::Bicycle: return "avoid_routing_options_bicycle";
  case VehicleType::Pedestrian: return "avoid_routing_options_pedestrian";
  case VehicleType::Transit: return {};
  case VehicleType::Count: break;
  }
  CHECK(false, (vehicleType));
  return {};
}
}  // namespace

RoutingOptions::RoadType RoutingOptions::GetSupportedOptions(VehicleType vehicleType)
{
  switch (vehicleType)
  {
  case VehicleType::Car: return Toll | Motorway | Ferry | Dirty;
  case VehicleType::Bicycle: return Ferry | Dirty | Steps;
  case VehicleType::Pedestrian: return Ferry | Dirty | Steps | DifficultTrail;
  case VehicleType::Transit: return 0;
  case VehicleType::Count: break;
  }
  CHECK(false, (vehicleType));
  return 0;
}

std::optional<VehicleType> RoutingOptions::GetVehicleType(RouterType routerType)
{
  switch (routerType)
  {
  case RouterType::Vehicle: return VehicleType::Car;
  case RouterType::Bicycle: return VehicleType::Bicycle;
  case RouterType::Pedestrian: return VehicleType::Pedestrian;
  case RouterType::Transit: return VehicleType::Transit;
  case RouterType::Ruler: return {};
  case RouterType::Count: break;
  }
  CHECK(false, (routerType));
  return {};
}

std::optional<RoutingOptions::Road> RoutingOptions::RoadFromId(uint32_t id)
{
  switch (id)
  {
  case Usual:
  case Toll:
  case Motorway:
  case Ferry:
  case Dirty:
  case Steps:
  case DifficultTrail: return static_cast<Road>(id);
  default: return {};
  }
}

// static
RoutingOptions RoutingOptions::LoadFromSettings(VehicleType vehicleType)
{
  auto const key = SettingsKey(vehicleType);
  uint32_t mask = 0;
  if (!key.empty())
    settings::TryGet(key, mask);
  return RoutingOptions(static_cast<RoadType>(mask & GetSupportedOptions(vehicleType)));
}

// static
void RoutingOptions::SaveToSettings(VehicleType vehicleType, RoutingOptions options)
{
  auto const key = SettingsKey(vehicleType);
  if (!key.empty())
    settings::Set(key, static_cast<uint32_t>(options.GetOptions() & GetSupportedOptions(vehicleType)));
}

// static
bool RoutingOptions::LoadRouteOptimizationFromSettings()
{
  return settings::IsEnabled(kRouteOptimizationEnabledKey);
}

// static
void RoutingOptions::SaveRouteOptimizationToSettings(bool enabled)
{
  settings::Set(kRouteOptimizationEnabledKey, enabled);
}

// static
bool RoutingOptions::IsValidMaxSpeedKMpH(double maxSpeedKMpH)
{
  return std::isfinite(maxSpeedKMpH) && maxSpeedKMpH >= kMinMaxSpeedKMpH && maxSpeedKMpH <= kMaxMaxSpeedKMpH;
}

// static
std::optional<double> RoutingOptions::LoadMaxSpeedFromSettings()
{
  double speed = 0.0;
  if (settings::Get(kRoutingMaxSpeedKMpHKey, speed) && IsValidMaxSpeedKMpH(speed))
    return speed;
  return std::nullopt;
}

// static
void RoutingOptions::SaveMaxSpeedToSettings(std::optional<double> maxSpeedKMpH)
{
  if (maxSpeedKMpH.has_value() && IsValidMaxSpeedKMpH(*maxSpeedKMpH))
    settings::Set(kRoutingMaxSpeedKMpHKey, *maxSpeedKMpH);
  else
    settings::Delete(kRoutingMaxSpeedKMpHKey);
}

void RoutingOptions::Add(RoutingOptions::Road type)
{
  m_options |= static_cast<RoadType>(type);
}

void RoutingOptions::Remove(RoutingOptions::Road type)
{
  m_options &= ~static_cast<RoadType>(type);
}

bool RoutingOptions::Has(RoutingOptions::Road type) const
{
  return (m_options & static_cast<RoadType>(type)) != 0;
}

std::string_view ToString(RoadRoutingStrategy strategy)
{
  switch (strategy)
  {
  case RoadRoutingStrategy::Normal: return "normal";
  case RoadRoutingStrategy::DistanceBiased: return "distance_biased";
  }
  UNREACHABLE();
}

std::map<std::string, std::string> RoadRoutingPreferences::ToTrackProperties() const
{
  std::map<std::string, std::string> properties;
  properties.emplace("routing.road.strategy", ToString(m_strategy));

  // Stable file keys. Explicit false and an absent preference have different meanings on restore.
  std::pair<RoutingOptions::Road, char const *> constexpr avoidances[] = {
      {RoutingOptions::Toll, "routing.avoid.toll"},
      {RoutingOptions::Motorway, "routing.avoid.motorway"},
      {RoutingOptions::Ferry, "routing.avoid.ferry"},
      {RoutingOptions::Dirty, "routing.avoid.unpaved"},
      {RoutingOptions::Steps, "routing.avoid.steps"},
      {RoutingOptions::DifficultTrail, "routing.avoid.difficult_trails"}};
  auto const supported = RoutingOptions::GetSupportedOptions(m_vehicleType);
  for (auto const & [road, key] : avoidances)
    if (supported & road)
      properties.emplace(key, m_avoidances.Has(road) ? "true" : "false");
  return properties;
}

// RoutingOptionsClassifier ---------------------------------------------------------------------------

RoutingOptionsClassifier::RoutingOptionsClassifier(bool includeDirtyRoadClasses)
{
  Classificator const & c = classif();

  std::pair<std::vector<std::string>, RoutingOptions::Road> const types[] = {
      {{"highway", "motorway"}, RoutingOptions::Road::Motorway},

      {{"hwtag", "toll"}, RoutingOptions::Road::Toll},

      {{"route", "ferry"}, RoutingOptions::Road::Ferry},

      {{"psurface", "unpaved_bad"}, RoutingOptions::Road::Dirty},
      {{"psurface", "unpaved_good"}, RoutingOptions::Road::Dirty},

      {{"highway", "steps"}, RoutingOptions::Road::Steps},

      {{"highway", "path", "difficult"}, RoutingOptions::Road::DifficultTrail},
      {{"highway", "path", "expert"}, RoutingOptions::Road::ExpertTrail}};

  char const * const dirtyRoadClasses[] = {"track", "road"};
  m_data.Reserve(std::size(types) + (includeDirtyRoadClasses ? std::size(dirtyRoadClasses) : 0));
  for (auto const & data : types)
    m_data.Insert(c.GetTypeByPath(data.first), data.second);
  if (includeDirtyRoadClasses)
    for (auto const * roadClass : dirtyRoadClasses)
      m_data.Insert(c.GetTypeByPath({"highway", roadClass}), RoutingOptions::Dirty);
  m_data.FinishBuilding();
}

std::optional<RoutingOptions::Road> RoutingOptionsClassifier::Get(uint32_t type) const
{
  if (auto const * road = m_data.Find(type))
    return *road;

  // In case of highway-motorway-bridge.
  if (auto const baseType = ftype::Trunc(type, 2); baseType != type)
    if (auto const * road = m_data.Find(baseType))
      return *road;
  return {};
}

RoutingOptionsClassifier const & RoutingOptionsClassifier::Instance(VehicleType vehicleType)
{
  ASSERT(vehicleType != VehicleType::Transit && vehicleType != VehicleType::Count, (vehicleType));
  // Only driving treats tracks and generic roads as unpaved regardless of their mapped surface.
  static RoutingOptionsClassifier const withRoadClasses(true);
  static RoutingOptionsClassifier const surfaceOnly(false);
  return vehicleType == VehicleType::Car ? withRoadClasses : surfaceOnly;
}

std::string DebugPrint(RoadRoutingStrategy strategy)
{
  return std::string(ToString(strategy));
}

std::string DebugPrint(RoutingOptions const & routingOptions)
{
  std::ostringstream ss;
  ss << "RoutingOptions: {";

  bool wasAppended = false;
  auto const append = [&](RoutingOptions::Road road)
  {
    if (routingOptions.Has(road))
    {
      wasAppended = true;
      ss << " | " << DebugPrint(road);
    }
  };

  append(RoutingOptions::Road::Usual);
  append(RoutingOptions::Road::Toll);
  append(RoutingOptions::Road::Motorway);
  append(RoutingOptions::Road::Ferry);
  append(RoutingOptions::Road::Dirty);
  append(RoutingOptions::Road::Steps);
  append(RoutingOptions::Road::DifficultTrail);
  append(RoutingOptions::Road::ExpertTrail);

  if (wasAppended)
    ss << " | ";

  ss << "}";

  return ss.str();
}

std::string DebugPrint(RoutingOptions::Road type)
{
  switch (type)
  {
  case RoutingOptions::Road::Toll: return "toll";
  case RoutingOptions::Road::Motorway: return "motorway";
  case RoutingOptions::Road::Ferry: return "ferry";
  case RoutingOptions::Road::Dirty: return "dirty";
  case RoutingOptions::Road::Steps: return "steps";
  case RoutingOptions::Road::DifficultTrail: return "difficult trail";
  case RoutingOptions::Road::ExpertTrail: return "expert trail";
  case RoutingOptions::Road::Usual: return "usual";
  case RoutingOptions::Road::Max: return "max";
  }

  UNREACHABLE();
}

RoutingOptionSetter::RoutingOptionSetter(RoutingOptions::RoadType roadsMask, VehicleType vehicleType)
  : m_vehicleType(vehicleType)
{
  auto const key = SettingsKey(vehicleType);
  std::string value;
  if (!key.empty() && settings::Get(key, value))
    m_saved = value;
  RoutingOptions::SaveToSettings(vehicleType, RoutingOptions(roadsMask));
}

RoutingOptionSetter::~RoutingOptionSetter()
{
  auto const key = SettingsKey(m_vehicleType);
  if (key.empty())
    return;
  if (m_saved)
    settings::Set(key, *m_saved);
  else
    settings::Delete(key);
}

MaxSpeedConstraintSetter::MaxSpeedConstraintSetter(double maxSpeedKMpH)
  : m_saved(RoutingOptions::LoadMaxSpeedFromSettings())
{
  RoutingOptions::SaveMaxSpeedToSettings(maxSpeedKMpH > 0.0 ? std::make_optional(maxSpeedKMpH) : std::nullopt);
}

MaxSpeedConstraintSetter::~MaxSpeedConstraintSetter()
{
  RoutingOptions::SaveMaxSpeedToSettings(m_saved);
}

}  // namespace routing
