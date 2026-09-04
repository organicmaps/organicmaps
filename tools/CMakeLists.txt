# Libraries shared by the tools in these directories and by their tests.
if (OMIM_TESTS_OR_TOOLS)
  add_subdirectory(openlr)
  add_subdirectory(poly_borders)
  add_subdirectory(track_analyzing)
endif()

omim_add_tool_subdirectory(geo_index_benchmark)
omim_add_tool_subdirectory(mwm_viewer)
omim_add_tool_subdirectory(topography_generator)
omim_add_tool_subdirectory(track_generator)
if (NOT SKIP_QT_GUI)
  omim_add_tool_subdirectory(skin_generator)
endif()
