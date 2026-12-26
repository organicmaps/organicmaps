#include "platform/location_service/location_service.hpp"

#if defined(APPLE_LOCATION_SERVICE)
std::unique_ptr<location::LocationService> CreateAppleLocationService(location::LocationObserver &);
#elif defined(GEOCLUE2_LOCATION_SERVICE)
#include "platform/location_service/geoclue2_location_service.hpp"
#elif defined(QT_LOCATION_SERVICE)
std::unique_ptr<location::LocationService> CreateQtLocationService(location::LocationObserver &);
#endif

namespace location
{
class UnavailableLocationService final : public LocationService
{
public:
  using LocationService::LocationService;
  void Start() override { m_observer.OnLocationError(ENotSupported); }
  void Stop() override {}
};
}  // namespace location

std::unique_ptr<location::LocationService> CreateDesktopLocationService(location::LocationObserver & observer)
{
#if defined(GEOCLUE2_LOCATION_SERVICE)
  // The desktop ID of the Qt app, as in qt/main.cpp and the name of its .desktop file.
  return std::make_unique<location::GeoClue2LocationService>(observer, "app.organicmaps.desktop");
#elif defined(QT_LOCATION_SERVICE)
  return CreateQtLocationService(observer);
#elif defined(APPLE_LOCATION_SERVICE)
  return CreateAppleLocationService(observer);
#else
  return std::make_unique<location::UnavailableLocationService>(observer);
#endif
}
