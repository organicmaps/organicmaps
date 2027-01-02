project(location_service_tests)

set(SRC position_filter_tests.cpp)

if (GEOCLUE2_LOCATION_SERVICE)
  omim_add_test(${PROJECT_NAME} ${SRC} fake_geoclue2_services.hpp geoclue2_location_service_tests.cpp NO_PLATFORM_INIT)
  target_link_libraries(${PROJECT_NAME} PRIVATE PkgConfig::GEOCLUE)
  set_tests_properties(${PROJECT_NAME} PROPERTIES ENVIRONMENT "GTK_USE_PORTAL=0;G_DEBUG=fatal-criticals")
  if (GEOCLUE_VERSION VERSION_GREATER_EQUAL 2.7.2)
    target_compile_definitions(${PROJECT_NAME} PRIVATE "GEOCLUE_PORTAL")
    # GClueSimple caches its backend selection: test the portal in a separate process.
    add_test(NAME location_service_portal_tests
      COMMAND ${PROJECT_NAME} --filter=GeoClue2LocationService_AsyncLifecycle)
    set_tests_properties(location_service_portal_tests PROPERTIES
      LABELS omim-test ENVIRONMENT "GTK_USE_PORTAL=1;G_DEBUG=fatal-criticals")
  endif()
else()
  if (NOT APPLE_LOCATION_SERVICE)
    # Without a provider, as on Windows, the factory returns the fallback.
    list(APPEND SRC unavailable_location_service_tests.cpp)
  endif()
  # The Qt adapter is used on Sailfish OS, which builds no tests. Test it where Qt 6 Positioning is installed
  # next to the Qt found above. Not together with GeoClue2: those tests run the GLib main context themselves.
  find_package(Qt6 QUIET OPTIONAL_COMPONENTS Positioning)
  if (TARGET Qt6::Positioning)
    omim_add_test(${PROJECT_NAME} ${SRC} ../qt_location_service.cpp ../qt_location_service.hpp
      qt_location_service_tests.cpp NO_PLATFORM_INIT REQUIRE_QT)
    target_link_libraries(${PROJECT_NAME} PRIVATE Qt6::Positioning)
    set_target_properties(${PROJECT_NAME} PROPERTIES AUTOMOC ON)
  else()
    omim_add_test(${PROJECT_NAME} ${SRC} NO_PLATFORM_INIT)
  endif()
endif()

target_link_libraries(${PROJECT_NAME} PRIVATE location_service)
