#include "gtk/gtk_tests/x11_desktop.hpp"

#include "base/assert.hpp"

#include <gdk/x11/gdkx.h>

#include <X11/Xatom.h>
#include <X11/extensions/XTest.h>

namespace gtk_test_support
{
namespace
{
Display * XDisplay()
{
  return gdk_x11_display_get_xdisplay(gdk_display_get_default());
}

Window XWindow(GtkWindow * window)
{
  return gdk_x11_surface_get_xid(gtk_native_get_surface(GTK_NATIVE(window)));
}

void SetHidden(GtkWindow * window, bool hidden)
{
  Display * display = XDisplay();
  Atom const hiddenAtom = XInternAtom(display, "_NET_WM_STATE_HIDDEN", False);
  XChangeProperty(display, XWindow(window), XInternAtom(display, "_NET_WM_STATE", False), XA_ATOM, 32, PropModeReplace,
                  reinterpret_cast<unsigned char const *>(&hiddenAtom), hidden ? 1 : 0);
  XFlush(display);
}
}  // namespace

X11Desktop::X11Desktop()
{
  auto * display = gdk_display_get_default();
  CHECK(display && GDK_IS_X11_DISPLAY(display), ("Run this test with GDK_BACKEND=x11 in Xvfb, e.g. xvfb-run ctest"));
  int event = 0, error = 0, major = 0, minor = 0;
  CHECK(XTestQueryExtension(XDisplay(), &event, &error, &major, &minor), ("The X server has no XTEST extension"));

  // A window manager would overwrite the state set by the test.
  Atom type = None;
  int format = 0;
  unsigned long items = 0, remaining = 0;
  unsigned char * data = nullptr;
  CHECK_EQUAL(XGetWindowProperty(XDisplay(), DefaultRootWindow(XDisplay()),
                                 XInternAtom(XDisplay(), "_NET_SUPPORTING_WM_CHECK", False), 0, 1, False,
                                 AnyPropertyType, &type, &format, &items, &remaining, &data),
              Success, ());
  if (data)
    XFree(data);
  CHECK(type == None, ("Run this test in an X server without a window manager, e.g. xvfb-run ctest"));
}

void X11Desktop::Minimize(GtkWindow * window)
{
  SetHidden(window, true);
}

void X11Desktop::Restore(GtkWindow * window)
{
  SetHidden(window, false);
}

void X11Desktop::PressKey(guint keyval)
{
  // GDK key values are X keysyms.
  KeyCode const code = XKeysymToKeycode(XDisplay(), keyval);
  CHECK_NOT_EQUAL(code, 0, (keyval));
  XTestFakeKeyEvent(XDisplay(), code, True, CurrentTime);
  XTestFakeKeyEvent(XDisplay(), code, False, CurrentTime);
  XFlush(XDisplay());
}
}  // namespace gtk_test_support
