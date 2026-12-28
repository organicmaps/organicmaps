project(search_tests)

set(SRC
  algos_tests.cpp
  bookmarks_processor_tests.cpp
  feature_offset_match_tests.cpp
  geocoder_v2_tests.cpp
  highlighting_tests.cpp
  house_numbers_matcher_test.cpp
  house_to_street_table_tests.cpp
  interval_set_test.cpp
  keyword_lang_matcher_test.cpp
  keyword_matcher_test.cpp
  latlon_match_test.cpp
  localities_source_tests.cpp
  locality_finder_test.cpp
  locality_scorer_test.cpp
  locality_selector_test.cpp
  mem_search_index_tests.cpp
  point_rect_matcher_tests.cpp
  query_saver_tests.cpp
  ranking_tests.cpp
  results_tests.cpp
  region_info_getter_tests.cpp
  search_index_values_tests.cpp
  segment_tree_tests.cpp
  suggest_tests.cpp
  string_match_test.cpp
  irish_grid_coords_match_test.cpp
  os_grid_coords_match_test.cpp
  utm_mgrs_coords_match_test.cpp
)

omim_add_test(${PROJECT_NAME} ${SRC})

target_link_libraries(${PROJECT_NAME}
  PRIVATE
    generator_tests_support
    platform_tests_support
    search_tests_support
    search
    kml
)
