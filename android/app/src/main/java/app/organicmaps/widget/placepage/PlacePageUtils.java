package app.organicmaps.widget.placepage;

import android.app.KeyguardManager;
import android.content.Context;
import android.content.res.Resources;
import android.os.Build;
import android.view.Menu;
import android.view.View;
import android.widget.PopupMenu;
import androidx.annotation.NonNull;
import androidx.core.graphics.Insets;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowInsetsCompat;
import app.organicmaps.MwmApplication;
import app.organicmaps.R;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.util.Utils;
import app.organicmaps.util.WindowInsetUtils;
import com.google.android.material.bottomsheet.BottomSheetBehavior;
import java.util.List;

public class PlacePageUtils
{
  public static void updateMapViewport(@NonNull View parent, int placePageDistanceToTop, int viewportMinHeight)
  {
    parent.post(() -> {
      // Because of the post(), this lambda is called after the car.SurfaceRenderer.onStableAreaChanged() and breaks the
      // visibleRect configuration
      if (MwmApplication.from(parent.getContext()).getDisplayManager().isCarDisplayUsed())
        return;
      if (placePageDistanceToTop >= viewportMinHeight)
        setMapVisibleRect(parent, placePageDistanceToTop);
    });
  }

  // The visible map ends at |bottom| and, while the navigation panel takes the start side of the
  // screen (landscape, tablets), starts past that panel.
  public static void setMapVisibleRect(@NonNull View map, int bottom)
  {
    final int width = map.getWidth();
    if (width == 0 || bottom <= 0)
      return;
    final Resources res = map.getResources();
    final boolean isRtl = map.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL;
    int panel = 0;
    if (RoutingController.get().isNavigating() && !res.getBoolean(R.bool.nav_full_width_card))
    {
      // The panel is shifted past a side cutout, the same way NavigationController places it.
      final WindowInsetsCompat windowInsets = ViewCompat.getRootWindowInsets(map);
      final Insets insets =
          windowInsets != null ? windowInsets.getInsets(WindowInsetUtils.TYPE_SAFE_DRAWING) : Insets.NONE;
      final int startMargin =
          Math.max(res.getDimensionPixelSize(R.dimen.nav_side_margin_min), isRtl ? insets.right : insets.left);
      panel = res.getDimensionPixelSize(R.dimen.nav_menu_landscape_width) + startMargin;
    }
    // A split-screen window can be narrower than the panel, and an inverted rect asserts natively.
    if (panel >= width)
      panel = 0;
    if (isRtl)
      Framework.nativeSetVisibleRect(0, 0, width - panel, bottom);
    else
      Framework.nativeSetVisibleRect(panel, 0, width, bottom);
  }

  public static boolean isSettlingState(@BottomSheetBehavior.State int state)
  {
    return state == BottomSheetBehavior.STATE_SETTLING;
  }

  public static boolean isDraggingState(@BottomSheetBehavior.State int state)
  {
    return state == BottomSheetBehavior.STATE_DRAGGING;
  }

  static boolean isCollapsedState(@BottomSheetBehavior.State int state)
  {
    return state == BottomSheetBehavior.STATE_COLLAPSED;
  }

  static boolean isExpandedState(@BottomSheetBehavior.State int state)
  {
    return state == BottomSheetBehavior.STATE_EXPANDED;
  }

  public static boolean isHiddenState(@BottomSheetBehavior.State int state)
  {
    return state == BottomSheetBehavior.STATE_HIDDEN;
  }

  @NonNull
  static String toString(@BottomSheetBehavior.State int state)
  {
    return switch (state)
    {
      case BottomSheetBehavior.STATE_EXPANDED -> "EXPANDED";
      case BottomSheetBehavior.STATE_COLLAPSED -> "COLLAPSED";
      case BottomSheetBehavior.STATE_HALF_EXPANDED -> "HALF_EXPANDED";
      case BottomSheetBehavior.STATE_DRAGGING -> "DRAGGING";
      case BottomSheetBehavior.STATE_SETTLING -> "SETTLING";
      case BottomSheetBehavior.STATE_HIDDEN -> "HIDDEN";
      default -> throw new AssertionError("Unsupported state detected: " + state);
    };
  }

  public static void copyToClipboard(Context context, View frame, String text)
  {
    copyToClipboard(context, frame.getRootView().findViewById(R.id.pp_buttons_layout), frame, text);
  }

  public static void copyToClipboard(Context context, View snackbarContainer, View frame, String text)
  {
    Utils.copyTextToClipboard(context, text);

    KeyguardManager keyguardManager = (KeyguardManager) context.getSystemService(Context.KEYGUARD_SERVICE);
    // Starting from API 33, the automatic system control that shows copied text is displayed.
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU || keyguardManager.isDeviceLocked())
    {
      Utils.showSnackbarAbove(snackbarContainer, frame, context.getString(R.string.copied_to_clipboard, text));
    }
  }

  public static void showCopyPopup(Context context, View popupAnchor, List<String> items)
  {
    final PopupMenu popup = new PopupMenu(context, popupAnchor);
    final Menu menu = popup.getMenu();
    final String copyText = context.getResources().getString(android.R.string.copy);
    // A menu item can be clicked after PlacePageButtons is removed from the Views hierarchy so
    // let's find a container for the snackbar outside of PlacePageButtons and in advance.
    final View snackbarTarget = (View) popupAnchor.getRootView().findViewById(R.id.pp_buttons_layout).getParent();

    for (int i = 0; i < items.size(); i++)
      menu.add(Menu.NONE, i, i, String.format("%s %s", copyText, items.get(i)));

    popup.setOnMenuItemClickListener(item -> {
      final String text = items.get(item.getItemId());
      copyToClipboard(context, snackbarTarget, popupAnchor, text);
      return true;
    });
    popup.show();
  }
}
