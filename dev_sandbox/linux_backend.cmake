set(DEV_SANDBOX_WAYLAND_AVAILABLE FALSE)

find_package(PkgConfig QUIET)
if (PKG_CONFIG_FOUND)
  pkg_check_modules(Wayland QUIET
    wayland-client>=0.2.7
    wayland-cursor>=0.2.7
    wayland-egl>=0.2.7
    xkbcommon>=0.5.0)
endif()

# Protocol generation runs on the build host, even when libraries use a sysroot.
find_program(WAYLAND_SCANNER_EXECUTABLE NAMES wayland-scanner NO_CMAKE_FIND_ROOT_PATH)
if (NOT PKG_CONFIG_FOUND OR NOT Wayland_FOUND OR NOT WAYLAND_SCANNER_EXECUTABLE)
  message(WARNING "Skipping dev_sandbox: Wayland development dependencies are unavailable."
                  " Install pkg-config, Wayland and xkbcommon development packages, and wayland-scanner."
                  " See docs/INSTALL.md, or disable the sandbox with BUILD_DEV_SANDBOX=OFF.")
  return()
endif()

# Normal variables override upstream cache switches in reused build directories.
set(GLFW_BUILD_WAYLAND ON)
set(GLFW_BUILD_X11 OFF)
set(DEV_SANDBOX_WAYLAND_AVAILABLE TRUE)
