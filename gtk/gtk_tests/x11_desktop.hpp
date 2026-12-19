#pragma once

#include <gtk/gtk.h>

namespace gtk_test_support
{
// Takes the roles of the window manager and the keyboard in a bare X server such as Xvfb:
// gtk_window_minimize() needs a window manager, and GTK cannot synthesize key events. Kept apart
// from other sources because the Xlib headers define macros such as None and Status.
class X11Desktop
{
public:
  X11Desktop();

  // Sets the state that a window manager publishes for a minimized window. GDK reads it on
  // PropertyNotify (gdk_check_wm_state_changed) and reports the window as minimized and suspended.
  void Minimize(GtkWindow * window);
  // Clears the minimized state. Keyboard focus stays on the window: without a window manager
  // gtk_window_present() sets it, and minimizing does not move it.
  void Restore(GtkWindow * window);
  // Presses and releases the key through XTEST, so that the event takes the usual path in GTK.
  void PressKey(guint keyval);
};
}  // namespace gtk_test_support
