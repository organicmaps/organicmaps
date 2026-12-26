#include "testing/testing.hpp"

#include "platform/location_service/location_service.hpp"

namespace unavailable_location_service_tests
{
struct Observer final : location::LocationObserver
{
  int errors = 0;
  location::TLocationError lastError = location::ENoError;
  void OnLocationUpdated(location::GpsInfo const &) override {}
  void OnLocationError(location::TLocationError error) override
  {
    ++errors;
    lastError = error;
  }
};

UNIT_TEST(UnavailableLocationService_EveryStartReportsNotSupported)
{
  Observer observer;
  auto const service = CreateDesktopLocationService(observer);
  for (int attempt = 1; attempt <= 2; ++attempt)
  {
    service->Start();
    TEST_EQUAL(observer.errors, attempt, ());
    TEST_EQUAL(observer.lastError, location::ENotSupported, ());
    service->Stop();
  }
}
}  // namespace unavailable_location_service_tests
