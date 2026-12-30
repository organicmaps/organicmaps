project(dev_sandbox)

if (PLATFORM_LINUX)
  include(linux_backend.cmake)
  if (NOT DEV_SANDBOX_WAYLAND_AVAILABLE)
    return()
  endif()
endif()

set(SRC
  context_factory.hpp
  glfw.hpp
  glfw_window.cpp
  glfw_window.hpp
  main.cpp
  imgui_renderer.cpp
  imgui_renderer.hpp
)

if (PLATFORM_MAC)
  # Metal language support. dev_sandbox is its only CMake consumer: iOS compiles
  # the same libs/shaders/Metal/*.metal via xcode/omim.xcworkspace.
  list(APPEND CMAKE_MODULE_PATH ${OMIM_ROOT}/3party/CMake-MetalShaderSupport/cmake)
  include(CheckLanguage)
  include(MetalShaderSupport)

  # The Metal compiler lives in an on-demand cryptex mount whose path suffix changes on
  # every remount, so a cached path goes dead. check_language() skips detection while the
  # variable is set (NOTFOUND included), and enable_language() would reuse the dead path
  # recorded in the info file, which upstream re-resolves only at an unchanged version.
  if (NOT EXISTS "${CMAKE_Metal_COMPILER}")
    unset(CMAKE_Metal_COMPILER CACHE)
    file(REMOVE "${CMAKE_PLATFORM_INFO_DIR}/CMakeMetalCompiler.cmake")
  endif()
  check_language(Metal)

  if (NOT CMAKE_Metal_COMPILER)
    # The shaders target below would still be generated, but with unexpanded rule
    # placeholders that fail the build with a cryptic message.
    message(WARNING "Skipping dev_sandbox: no Metal toolchain."
                    " Install it with: xcodebuild -downloadComponent MetalToolchain")
    return()
  endif()
  enable_language(Metal)

  append(SRC
    main.mm
    ../iphone/Maps/Core/MapRendering/MetalContextFactory.h
    ../iphone/Maps/Core/MapRendering/MetalContextFactory.mm
  )

  file(GLOB_RECURSE SHADER_SOURCES_FILES ${OMIM_ROOT}/libs/shaders/Metal/*.metal)
  add_metal_shader_library(shaders_metal
    ${SHADER_SOURCES_FILES}
  )
endif()

set(GLFW_BUILD_DOCS OFF)
set(GLFW_BUILD_EXAMPLES OFF)
set(GLFW_BUILD_TESTS OFF)
set(GLFW_INSTALL OFF)
set(GLFW_VULKAN_STATIC OFF)

function(add_sandbox_glfw)
  # Function scope disables ARC for GLFW without changing the sandbox's flags.
  set(CMAKE_OBJC_FLAGS "")
  add_subdirectory(${OMIM_ROOT}/3party/glfw ${CMAKE_CURRENT_BINARY_DIR}/glfw)
  set_target_properties(glfw PROPERTIES UNITY_BUILD OFF XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC NO)
endfunction()
add_sandbox_glfw()
if (PLATFORM_MAC AND BUILD_TESTING AND BUILD_OPENGL_TESTS)
  omim_add_test(sandbox_window_tests NO_PLATFORM_INIT glfw_window.cpp tests/window_geometry_tests.cpp)
  target_link_libraries(sandbox_window_tests PRIVATE glfw vulkan_wrapper)
endif()

add_subdirectory(${OMIM_ROOT}/3party/imgui ${CMAKE_CURRENT_BINARY_DIR}/imgui)

if (PLATFORM_LINUX)
  target_sources(glfw PRIVATE glfw_wayland_viewport.c)
  append(SRC
    main_linux.cpp
    tests/graphics_smoke.cpp
    tests/graphics_smoke.hpp
  )
endif()

if (PLATFORM_WIN)
  append(SRC
    main_windows.cpp
  )
endif()

omim_add_executable(${PROJECT_NAME} MACOSX_BUNDLE ${SRC})

target_link_libraries(${PROJECT_NAME}
  PRIVATE
    drape
    generator  # For borders::LoadBorders
    map
    gflags::gflags
    glfw
    imgui
    vulkan_wrapper
)

# Installing Vulkan SDK is optional, however without it Vulkan dynamic libraries
# should be discovered via system paths and validation layers may not be available
find_package(Vulkan QUIET)
if (Vulkan_FOUND)
  message(STATUS "Vulkan found")
  target_link_libraries(${PROJECT_NAME} PRIVATE Vulkan::Vulkan)
endif()

target_compile_definitions(${PROJECT_NAME} PUBLIC GL_SILENCE_DEPRECATION)
if (PLATFORM_MAC)
  target_embed_metal_shader_libraries(${PROJECT_NAME} shaders_metal)
  set_target_properties(${PROJECT_NAME} PROPERTIES XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES)
  # Xcode's multi-config generator puts the .app under $(CONFIGURATION)/ by default,
  # while copy_resources() writes directly to ${CMAKE_BINARY_DIR}/${BUNDLE_NAME}.app.
  # Force Xcode to drop the per-config subdir so resources end up in the running bundle.
  if (CMAKE_GENERATOR STREQUAL "Xcode")
    set_target_properties(${PROJECT_NAME} PROPERTIES
      XCODE_ATTRIBUTE_CONFIGURATION_BUILD_DIR "${CMAKE_BINARY_DIR}")
  endif()
endif()

target_compile_definitions(${PROJECT_NAME}
  PRIVATE
    $<$<BOOL:${PLATFORM_WIN}>:VK_USE_PLATFORM_WIN32_KHR>
    $<$<BOOL:${PLATFORM_ANDROID}>:VK_USE_PLATFORM_ANDROID_KHR>
)

target_include_directories(${PROJECT_NAME} PUBLIC ${OMIM_ROOT}/3party/glfw/include)
target_include_directories(${PROJECT_NAME} PUBLIC ${OMIM_ROOT}/3party/imgui)

set(BUNDLE_NAME "OMapsDevSandbox")
set(BUNDLE_DISPLAY_NAME "Organic Maps: Developer Sandbox")

set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME ${BUNDLE_NAME})

set(BUNDLE_EXECUTABLE ${BUNDLE_NAME})

set(BUNDLE_FOLDER ${CMAKE_BINARY_DIR}/${BUNDLE_NAME}.app)
set(RESOURCES_FOLDER ${BUNDLE_FOLDER}/Contents/Resources)
set(DATA_DIR ${OMIM_ROOT}/data)

function(copy_resources)
  foreach(file ${ARGN})
    file(COPY ${DATA_DIR}/${file} DESTINATION ${RESOURCES_FOLDER})
  endforeach()
endfunction()

# The bundle resources are only read on macOS, the other platforms resolve the data directory at run time.
if (PLATFORM_MAC)
  copy_resources(
    fonts
    symbols
    countries-strings
    vulkan_shaders

    categories.txt
    categories_cuisines.txt
    classificator.txt
    colors.txt
    countries.json
    drules_default.bin
    drules_outdoors.bin
    drules_vehicle.bin
    editor.config
    packed_polygons.bin
    patterns.txt
    transit_colors.txt
    types.txt
    World.mwm
    WorldCoasts.mwm
    ${OMIM_ICU_DATA_FILE}
  )
endif()
