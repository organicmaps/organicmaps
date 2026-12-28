omim_add_library(qt_designer
  build_common.cpp
  build_common.h
  build_drules.cpp
  build_drules.h
  build_style.cpp
  build_style.h
)

target_link_libraries(qt_designer PUBLIC indexer platform skin_generator Qt6::Widgets)
