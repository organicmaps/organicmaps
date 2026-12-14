#include "routing/routing_options.hpp"

#include "routing/router.hpp"

#include "platform/settings.hpp"

#include "indexer/classificator.hpp"

#include "base/assert.hpp"

#include <mutex>
#include <sstream>

namespace routing
{
// RoutingOptions -------------------------------------------------------------------------------------

std::string_view constexpr kRouteOptimizationEnabledKey = "RouteOptimizationEnabled";
std::string_view constexpr kBicycleSurfacePreferenceKey = "BicycleSurfacePreference";

namespace
{
// Keep the avoid mask and bias from the same surface selection when routing reads them on a worker.
std::mutex g_bicycleSurfaceSettingsMutex;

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
  case VehicleType::Pedestrian: return Ferry | Steps | DifficultTrail;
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

RoutePlanningOptions RoutePlanningOptions::LoadFromSettings(VehicleType vehicle)
{
  if (vehicle != VehicleType::Bicycle)
    return {RoutingOptions::LoadFromSettings(vehicle)};

  std::lock_guard lock(g_bicycleSurfaceSettingsMutex);
  RoutePlanningOptions options{RoutingOptions::LoadFromSettings(vehicle)};
  if (options.m_avoid.Has(RoutingOptions::Dirty))
    return options;

  uint32_t value = 0;
  if (settings::Get(kBicycleSurfacePreferenceKey, value) &&
      value < static_cast<uint32_t>(BicycleSurfacePreference::AvoidUnpaved))
    options.m_bicycleSurfaceBias = static_cast<BicycleSurfaceBias>(value);
  return options;
}

BicycleSurfacePreference RoutePlanningOptions::LoadBicycleSurfacePreference()
{
  auto const options = LoadFromSettings(VehicleType::Bicycle);
  if (options.m_avoid.Has(RoutingOptions::Dirty))
    return BicycleSurfacePreference::AvoidUnpaved;
  return static_cast<BicycleSurfacePreference>(options.m_bicycleSurfaceBias);
}

void RoutePlanningOptions::SaveBicycleSurfacePreference(BicycleSurfacePreference preference)
{
  auto const value = static_cast<int64_t>(preference);
  CHECK(preference >= BicycleSurfacePreference::Any && preference <= BicycleSurfacePreference::AvoidUnpaved,
        (preference));

  std::lock_guard lock(g_bicycleSurfaceSettingsMutex);
  auto avoids = RoutingOptions::LoadFromSettings(VehicleType::Bicycle);
  // The place page also updates the Dirty bit for Avoid unpaved.
  if (preference == BicycleSurfacePreference::AvoidUnpaved)
    avoids.Add(RoutingOptions::Dirty);
  else
    avoids.Remove(RoutingOptions::Dirty);
  settings::Update({{std::string(kBicycleSurfacePreferenceKey), settings::ToString(value)},
                    {std::string(SettingsKey(VehicleType::Bicycle)),
                     settings::ToString(static_cast<uint32_t>(avoids.GetOptions()))}});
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
  // Road classes alone do not establish an unpaved surface for cycling.
  static RoutingOptionsClassifier const withRoadClasses(true);
  static RoutingOptionsClassifier const surfaceOnly(false);
  switch (vehicleType)
  {
  case VehicleType::Bicycle: return surfaceOnly;
  case VehicleType::Car:
  case VehicleType::Pedestrian:
  case VehicleType::Transit: return withRoadClasses;
  case VehicleType::Count: break;
  }
  UNREACHABLE();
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

std::string DebugPrint(BicycleSurfaceBias bias)
{
  switch (bias)
  {
  case BicycleSurfaceBias::Any: return "Any";
  case BicycleSurfaceBias::PreferPaved: return "PreferPaved";
  case BicycleSurfaceBias::PreferUnpaved: return "PreferUnpaved";
  }
  return std::to_string(static_cast<int>(bias));
}

std::string DebugPrint(BicycleSurfacePreference preference)
{
  switch (preference)
  {
  case BicycleSurfacePreference::Any: return "Any";
  case BicycleSurfacePreference::PreferPaved: return "PreferPaved";
  case BicycleSurfacePreference::PreferUnpaved: return "PreferUnpaved";
  case BicycleSurfacePreference::AvoidUnpaved: return "AvoidUnpaved";
  }
  return std::to_string(static_cast<int64_t>(preference));
}

RoutingOptionSetter::RoutingOptionSetter(RoutingOptions::RoadType roadsMask, VehicleType vehicleType)
  : m_vehicleType(vehicleType)
{
  auto const key = SettingsKey(vehicleType);
  std::string value;
  if (!key.empty() && settings::Get(key, value))
    m_saved = value;
  if (vehicleType == VehicleType::Bicycle)
  {
    if (settings::Get(kBicycleSurfacePreferenceKey, value))
      m_savedBicycleSurface = value;
    settings::Delete(kBicycleSurfacePreferenceKey);
  }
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
  if (m_vehicleType == VehicleType::Bicycle)
  {
    if (m_savedBicycleSurface)
      settings::Set(kBicycleSurfacePreferenceKey, *m_savedBicycleSurface);
    else
      settings::Delete(kBicycleSurfacePreferenceKey);
  }
}

}  // namespace routing
