#include "internal.h"
#include "viewporter-client-protocol.h"

// GLFW 3.5 maintains scalingViewport on resize and destroys it with the window.
// Integer-scale compositors also need the configured destination while a frame
// at the old size is in flight, or they can reject the maximized surface.
GLFWAPI void EnableWaylandViewport(GLFWwindow * handle)
{
  _GLFWwindowWayland * window = &((_GLFWwindow *)handle)->wl;
  if (!_glfw.wl.viewporter || window->scalingViewport)
    return;

  window->scalingViewport = wp_viewporter_get_viewport(_glfw.wl.viewporter, window->surface);
  wp_viewport_set_destination(window->scalingViewport, window->width, window->height);
}
