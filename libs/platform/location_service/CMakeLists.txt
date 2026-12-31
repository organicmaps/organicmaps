project(location_service)

# Providers are built only for the apps: tool builds (SKIP_QT_GUI=ON, e.g. the generator) don't need their libraries.
if (NOT SKIP_QT_GUI AND PLATFORM_DESKTOP AND PLATFORM_LINUX)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(GEOCLUE REQUIRED IMPORTED_TARGET libgeoclue-2.0>=2.5.3)
  set(GEOCLUE2_LOCATION_SERVICE true)
elseif(NOT SKIP_QT_GUI AND PLATFORM_SAILFISH)
  # Sailfish OS has only GeoClue 1, which Qt Positioning supports.
  message("Building with Qt Positioning")
  find_package(Qt${OMIM_QT_VERSION} REQUIRED COMPONENTS Positioning)
  set(QT_LOCATION_SERVICE true)
elseif(NOT SKIP_QT_GUI AND PLATFORM_DESKTOP AND PLATFORM_MAC)
  set(APPLE_LOCATION_SERVICE true)
endif()

set(SRC
  location_service.cpp
  location_service.hpp
  position_filter.hpp
  $<$<BOOL:${APPLE_LOCATION_SERVICE}>:apple_location_service.mm>
  $<$<BOOL:${GEOCLUE2_LOCATION_SERVICE}>:geoclue2_location_service.cpp>
  $<$<BOOL:${GEOCLUE2_LOCATION_SERVICE}>:geoclue2_location_service.hpp>
  $<$<BOOL:${QT_LOCATION_SERVICE}>:qt_location_service.hpp>
  $<$<BOOL:${QT_LOCATION_SERVICE}>:qt_location_service.cpp>
)

omim_add_library(${PROJECT_NAME} ${SRC})

if (GEOCLUE2_LOCATION_SERVICE)
  target_compile_definitions(${PROJECT_NAME} PRIVATE "GEOCLUE2_LOCATION_SERVICE")
  # Older GClueSimple keeps the portal session open when it is stopped before the first fix.
  if (GEOCLUE_VERSION VERSION_GREATER_EQUAL 2.7.2)
    target_compile_definitions(${PROJECT_NAME} PRIVATE "GEOCLUE_PORTAL")
  else()
    message(WARNING "libgeoclue ${GEOCLUE_VERSION} is older than 2.7.2: location will not use xdg-desktop-portal, "
                    "so a Flatpak build needs direct access to GeoClue on the system bus")
  endif()
  target_link_libraries(${PROJECT_NAME} PRIVATE PkgConfig::GEOCLUE)
elseif(QT_LOCATION_SERVICE)
  target_compile_definitions(${PROJECT_NAME} PRIVATE "QT_LOCATION_SERVICE")
  target_link_libraries(${PROJECT_NAME} PRIVATE Qt${OMIM_QT_VERSION}::Positioning)
  set_target_properties(${PROJECT_NAME} PROPERTIES AUTOMOC ON)
elseif(APPLE_LOCATION_SERVICE)
  target_compile_definitions(${PROJECT_NAME} PRIVATE "APPLE_LOCATION_SERVICE")
  target_link_libraries(${PROJECT_NAME} PRIVATE -framework\ CoreLocation)
endif()

if (PLATFORM_SAILFISH AND NOT SKIP_QT_GUI)
  # Run by the Sailfish OS CI job, like qt_translations_check.
  omim_add_executable(location_service_check location_service_check.cpp)
  set_target_properties(location_service_check PROPERTIES EXCLUDE_FROM_ALL ON)
  target_link_libraries(location_service_check PRIVATE location_service base Qt${OMIM_QT_VERSION}::Positioning)
endif()

if (PLATFORM_DESKTOP)
  omim_add_test_subdirectory(location_service_tests)
endif()
