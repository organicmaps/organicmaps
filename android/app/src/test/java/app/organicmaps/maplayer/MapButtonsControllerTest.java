package app.organicmaps.maplayer;

import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.verifyNoInteractions;

import android.app.Application;
import android.view.View;
import java.util.Map;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.util.ReflectionHelpers;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class MapButtonsControllerTest
{
  @Test
  public void togglingSearchUsesSearchWheelVisibility()
  {
    final var controller = new MapButtonsController();
    final var button = mock(View.class);
    final var searchWheel = mock(SearchWheel.class);
    controller.mButtonsMap = Map.of(MapButtonsController.MapButtons.search, button);
    ReflectionHelpers.setField(controller, "mSearchWheel", searchWheel);

    controller.showButton(false, MapButtonsController.MapButtons.search);
    controller.showButton(true, MapButtonsController.MapButtons.search);

    verify(searchWheel).show(false);
    verify(searchWheel).show(true);
    verifyNoInteractions(button);
  }
}
