project(desktop)

QT6_ADD_RESOURCES(RES_SOURCES res/resources.qrc)

set(SRC
  about.cpp
  about.hpp
  bookmark_dialog.cpp
  bookmark_dialog.hpp
  bookmark_export.cpp
  bookmark_export.hpp
  build_style/build_common.cpp
  build_style/build_common.h
  build_style/build_drules.cpp
  build_style/build_drules.h
  build_style/build_phone_pack.cpp
  build_style/build_phone_pack.h
  build_style/build_skins.cpp
  build_style/build_skins.h
  build_style/build_statistics.cpp
  build_style/build_statistics.h
  build_style/build_style.cpp
  build_style/build_style.h
  build_style/run_tests.cpp
  build_style/run_tests.h
  create_feature_dialog.cpp
  create_feature_dialog.hpp
  draw_widget.cpp
  draw_widget.hpp
  editor_dialog.cpp
  editor_dialog.hpp
  html_processor.cpp
  html_processor.hpp
  info_dialog.cpp
  info_dialog.hpp
  main.cpp
  mainwindow.cpp
  mainwindow.hpp
  map_file_open.cpp
  map_file_open.hpp
  map_import.cpp
  map_import.hpp
  mwms_borders_selection.cpp
  mwms_borders_selection.hpp
  osm_auth_dialog.cpp
  osm_auth_dialog.hpp
  place_page_dialog_common.cpp
  place_page_dialog_common.hpp
  place_page_dialog_developer.cpp
  place_page_dialog_developer.hpp
  place_page_dialog_user.cpp
  place_page_dialog_user.hpp
  preferences_dialog.cpp
  preferences_dialog.hpp
  popup_menu_holder.cpp
  popup_menu_holder.hpp
  routing_settings_dialog.cpp
  routing_settings_dialog.hpp
  routing_turns_visualizer.cpp
  routing_turns_visualizer.hpp
  ruler.cpp
  ruler.hpp
  screenshoter.cpp
  screenshoter.hpp
  search_panel.cpp
  search_panel.hpp
  selection.hpp
  update_dialog.cpp
  update_dialog.hpp
)

omim_add_executable(${PROJECT_NAME} MACOSX_BUNDLE ${RES_SOURCES} ${SRC})

set_target_properties(${PROJECT_NAME} PROPERTIES AUTOMOC ON)

set(OMIM_DESKTOP_UPDATE_URL "" CACHE STRING "Official app update page for the desktop package")
if (OMIM_DESKTOP_UPDATE_URL)
  target_compile_definitions(${PROJECT_NAME} PRIVATE OMIM_DESKTOP_UPDATE_URL="${OMIM_DESKTOP_UPDATE_URL}")
endif()

include(OmimQtTranslations)

target_link_libraries(${PROJECT_NAME}
  PRIVATE
    generator  # For borders::LoadBorders
    qt_common
    map
    Qt6::Network
    gflags::gflags
    location_service
    qt_translations
)

if (BUILD_DESIGNER)
  target_link_libraries(${PROJECT_NAME} PRIVATE generator)
  set(BUNDLE_NAME "OrganicMaps.Designer")
  set(BUNDLE_DISPLAY_NAME "Organic Maps Designer")
  set(BUNDLE_ICON designer.icns)
else()
  set(BUNDLE_NAME "OrganicMaps")
  set(BUNDLE_DISPLAY_NAME "Organic Maps")
  set(BUNDLE_ICON mac.icns)
endif()

set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME ${BUNDLE_NAME})

set(BUNDLE_EXECUTABLE ${BUNDLE_NAME})

set(BUNDLE_FOLDER ${CMAKE_BINARY_DIR}/${BUNDLE_NAME}.app)
set(RESOURCES_FOLDER ${BUNDLE_FOLDER}/Contents/Resources)
set(DATA_DIR ${OMIM_ROOT}/data)
set(RUNTIME_RESOURCES_FILE "${CMAKE_CURRENT_SOURCE_DIR}/runtime_resources.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${RUNTIME_RESOURCES_FILE}")
file(STRINGS "${RUNTIME_RESOURCES_FILE}" RUNTIME_RESOURCES)

function(copy_resources)
  foreach(file ${ARGN})
    file(COPY "${DATA_DIR}/${file}" DESTINATION "${RESOURCES_FOLDER}")
  endforeach()
endfunction()

# The bundle resources are only read on macOS, the other platforms resolve the data directory at run time.
if (PLATFORM_MAC)
  copy_resources(${RUNTIME_RESOURCES})
  if (NOT WITH_SYSTEM_PROVIDED_3PARTY)
    copy_resources(icudt78l.dat)
  endif()
  file(COPY ${PROJECT_SOURCE_DIR}/res/mac/${BUNDLE_ICON} DESTINATION ${RESOURCES_FOLDER})
endif()

if (PLATFORM_WIN)
  set(OMIM_WINDOWS_ICON "${CMAKE_CURRENT_SOURCE_DIR}/res/windows/windows.ico")
  configure_file(res/windows/windows.rc.in "${CMAKE_CURRENT_BINARY_DIR}/windows.rc" @ONLY)
  target_sources(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/windows.rc")

  if (NOT OMIM_WINDOWS_DISTRIBUTION STREQUAL "development")
    set_target_properties(${PROJECT_NAME} PROPERTIES WIN32_EXECUTABLE ON)
  endif()
endif()

if (PLATFORM_WIN AND NOT OMIM_WINDOWS_DISTRIBUTION STREQUAL "development")
  install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION . CONFIGURATIONS Release COMPONENT WindowsRuntime)
  if (NOT TARGET Qt6::windeployqt)
    message(FATAL_ERROR "The selected Qt installation has no Qt6::windeployqt target")
  endif()
  get_target_property(OMIM_WINDEPLOYQT_EXECUTABLE Qt6::windeployqt LOCATION)
  configure_file("${OMIM_ROOT}/cmake/windows/StageWindowsRuntime.cmake.in"
                 "${CMAKE_CURRENT_BINARY_DIR}/StageWindowsRuntime.cmake" @ONLY)
  install(CODE "include(\"${CMAKE_CURRENT_BINARY_DIR}/StageWindowsRuntime.cmake\")" COMPONENT WindowsRuntime)
else()
  install(TARGETS ${PROJECT_NAME} DESTINATION bin/)
  install(DIRECTORY ${OMIM_ROOT}/data DESTINATION share/organicmaps/)
endif()

if (PLATFORM_LINUX)
  if (NOT BUILD_DESIGNER)
    install(FILES ${OMIM_ROOT}/packaging/app.organicmaps.desktop.metainfo.xml DESTINATION share/metainfo/)
    install(FILES ${OMIM_ROOT}/qt/res/linux/app.organicmaps.desktop.desktop DESTINATION share/applications/)
    install(FILES ${OMIM_ROOT}/qt/res/linux/app.organicmaps.desktop.xml DESTINATION share/mime/packages/)
    install(FILES ${OMIM_ROOT}/qt/res/logo.png DESTINATION share/icons/hicolor/512x512/apps/ RENAME organicmaps.png)
  endif()
  # LICENSE is a source-tree symlink whose target directory is not installed.
  install(FILES ${OMIM_ROOT}/LICENSES/Apache-2.0.txt
          DESTINATION share/licenses/app.organicmaps.desktop/ RENAME LICENSE)
  install(FILES ${OMIM_ROOT}/NOTICE ${OMIM_ROOT}/DATA_LICENSE.txt
          DESTINATION share/licenses/app.organicmaps.desktop/)
endif()

if (PLATFORM_MAC)
  if (NOT APP_VERSION)
    set(BUNDLE_VERSION "UNKNOWN")
  else()
    set(BUNDLE_VERSION ${APP_VERSION})
  endif()

  set(bundle_plist "${CMAKE_CURRENT_BINARY_DIR}/generated/Info.plist")
  configure_file(res/mac/Info.plist.in "${bundle_plist}")
  if (BUILD_DESIGNER)
    # Only the regular app handles maps and terrain.
    foreach(key CFBundleDocumentTypes UTExportedTypeDeclarations)
      execute_process(COMMAND plutil -remove ${key} "${bundle_plist}" COMMAND_ERROR_IS_FATAL ANY)
    endforeach()
  endif()

  set_target_properties(${PROJECT_NAME}
    PROPERTIES
      OUTPUT_NAME ${BUNDLE_NAME}
      MACOSX_BUNDLE_INFO_PLIST "${bundle_plist}"
  )
endif()

if (PLATFORM_MAC AND BUILD_DESIGNER)
  execute_process(
    COMMAND cp -rf ${OMIM_ROOT}/data/symbols/mdpi/light/ ${OMIM_ROOT}/data/symbols/mdpi/design/
    COMMAND cp -rf ${OMIM_ROOT}/data/symbols/hdpi/light/ ${OMIM_ROOT}/data/symbols/hdpi/design/
    COMMAND cp -rf ${OMIM_ROOT}/data/symbols/xhdpi/light/ ${OMIM_ROOT}/data/symbols/xhdpi/design/
    COMMAND cp -rf ${OMIM_ROOT}/data/symbols/xxhdpi/light/ ${OMIM_ROOT}/data/symbols/xxhdpi/design/
    COMMAND cp -rf ${OMIM_ROOT}/data/symbols/6plus/light/ ${OMIM_ROOT}/data/symbols/6plus/design/
    COMMAND cp -rf ${OMIM_ROOT}/data/symbols/xxxhdpi/light/ ${OMIM_ROOT}/data/symbols/xxxhdpi/design/
    COMMAND cp -f ${OMIM_ROOT}/data/colors.txt ${OMIM_ROOT}/data/colors_design.txt
    COMMAND cp -f ${OMIM_ROOT}/data/patterns.txt ${OMIM_ROOT}/data/patterns_design.txt
  )

  copy_resources(
    colors_design.txt
    drules_design.bin
    mapcss-dynamic.txt
    mapcss-mapping.csv
    patterns_design.txt
    symbols/mdpi/design
    symbols/hdpi/design
    symbols/xhdpi/design
    symbols/xxhdpi/design
    symbols/xxxhdpi/design
    symbols/6plus/design
  )

  execute_process(
    COMMAND cp ${OMIM_ROOT}/tools/python/recalculate_geom_index.py ${RESOURCES_FOLDER}
    COMMAND cp ${OMIM_ROOT}/tools/python/generate_styles_override.py ${RESOURCES_FOLDER}
    COMMAND cp -rf ${OMIM_ROOT}/tools/kothic ${RESOURCES_FOLDER}/kothic/
    COMMAND cp -f ${OMIM_ROOT}/tools/python/stylesheet/drules_info.py ${RESOURCES_FOLDER}/kothic/src/
    COMMAND cp -rf ${OMIM_ROOT}/tools/python/stylesheet/ ${RESOURCES_FOLDER}/kothic/src/
  )

  # Generate DMG
  install(DIRECTORY ${DATA_DIR}/styles DESTINATION .)
  set(BUNDLES
    ${CMAKE_BINARY_DIR}/generator_tool.app
    ${CMAKE_BINARY_DIR}/skin_generator_tool.app
    ${CMAKE_BINARY_DIR}/style_tests.app
  )
  install(CODE "
    foreach(BUNDLE ${BUNDLE_FOLDER} ${BUNDLES})
      execute_process(
        COMMAND \"${QT_PATH}/bin/macdeployqt\" \"\${BUNDLE}\"
      )
    endforeach()
    foreach(BUNDLE ${BUNDLES})
      execute_process(
        COMMAND cp -rf \"\${BUNDLE}\" \"${RESOURCES_FOLDER}\"
      )
    endforeach()
  ")
  install(TARGETS ${PROJECT_NAME} DESTINATION .)

  set(CPACK_GENERATOR DragNDrop)
  set(CPACK_DMG_FORMAT UDZO)
  set(CPACK_DMG_VOLUME_NAME ${BUNDLE_NAME})
  set(CPACK_PACKAGE_ICON ${PROJECT_SOURCE_DIR}/res/mac/designer.icns)
  include(CPack)
elseif (PLATFORM_MAC AND BUILD_STANDALONE)
  add_custom_command(TARGET desktop POST_BUILD
    COMMAND "${QT_PATH}/bin/macdeployqt" ${BUNDLE_FOLDER}
    COMMAND ${Python3_EXECUTABLE} "${OMIM_ROOT}/tools/macdeployqtfix/macdeployqtfix.py" -q -nl ${BUNDLE_FOLDER}/Contents/MacOS/${BUNDLE_NAME} ${QT_PATH}
    COMMAND echo "Fixing Qt dependencies finished."
    VERBATIM
    COMMENT "Fixing Qt dependencies for standalone desktop app"
  )
endif()

add_subdirectory(qt_common)

omim_add_test_subdirectory(qt_tests)
