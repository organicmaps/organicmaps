project(storage_tests)

set(SRC
  background_downloader_tests.cpp
  countries_tests.cpp
  country_info_getter_tests.cpp
  country_name_getter_tests.cpp
  downloader_tests.cpp
  fake_map_files_downloader.cpp
  fake_map_files_downloader.hpp
  helpers.cpp
  helpers.hpp
  map_import_tests.cpp
  routing_helpers_tests.cpp
  simple_tree_test.cpp
  storage_download_tests.cpp
  storage_tests.cpp
  storage_terrain_tests.cpp
  task_runner.cpp
  task_runner.hpp
  test_map_files_downloader.cpp
  test_map_files_downloader.hpp
)

omim_add_test(${PROJECT_NAME} ${SRC} REQUIRE_QT REQUIRE_SERVER)

target_link_libraries(${PROJECT_NAME}
  PRIVATE
    platform_tests_support
    generator_tests_support
    storage
)
