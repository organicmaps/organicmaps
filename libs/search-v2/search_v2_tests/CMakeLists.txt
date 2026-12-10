project(search_v2_tests)

set(SRC
  category_tests.cpp
  compress_tests.cpp
  context_algorithms_tests.cpp
  feature_id_tests.cpp
  feature_mapping_tests.cpp
  multi_region_tests.cpp
  multilang_tests.cpp
  name_search_index_tests.cpp
  prediction_index_tests.cpp
  ranking_signals_tests.cpp
  results_aggregator_tests.cpp
  settings_tests.cpp
  tokenizer_tests.cpp
  trie_tests.cpp
  world_places_tests.cpp
)

omim_add_test(${PROJECT_NAME} ${SRC})
target_link_libraries(${PROJECT_NAME} PRIVATE search_v2)
