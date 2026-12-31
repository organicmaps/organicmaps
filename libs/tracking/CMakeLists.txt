project(tracking)

set(
  SRC
  connection.cpp
  connection.hpp
  protocol.cpp
  protocol.hpp
  reporter.cpp
  reporter.hpp
  archival_file.cpp
  archival_file.hpp
  archive.cpp
  archive.hpp
)

omim_add_library(${PROJECT_NAME} ${SRC})
target_link_libraries(${PROJECT_NAME}
  PUBLIC
    routing
    traffic

  PRIVATE
    base
    coding
    geometry
    platform
)

omim_add_test_subdirectory(tracking_tests)

if (USE_LIBFUZZER)
  add_subdirectory(tracking_fuzz_tests)
endif()
