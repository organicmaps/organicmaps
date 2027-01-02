package app.organicmaps.routing;

import static org.junit.Assert.assertEquals;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.when;

import android.app.Application;
import android.view.View;
import android.widget.TextView;
import androidx.fragment.app.FragmentActivity;
import app.organicmaps.MwmApplication;
import app.organicmaps.R;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.routing.ResultCodes;
import java.util.ArrayList;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 28)
public class RoutingErrorDialogTest
{
  @Test
  public void missingMapsShowsShortHeadingAndRouteExplanation()
  {
    try (var apps = mockStatic(MwmApplication.class); var countries = mockStatic(CountryItem.class);
         var host = Robolectric.buildActivity(FragmentActivity.class))
    {
      final MwmApplication application = mock(MwmApplication.class);
      when(application.getLocationHelper()).thenReturn(mock(LocationHelper.class));
      apps.when(() -> MwmApplication.from(any())).thenReturn(application);
      final CountryItem country = new CountryItem("France_Nice");
      country.name = "Nice";
      countries.when(() -> CountryItem.fill(country.id)).thenReturn(country);

      final FragmentActivity activity = host.get();
      activity.setTheme(R.style.MwmTheme);
      host.setup();
      final var manager = activity.getSupportFragmentManager();
      final var fragment = RoutingErrorDialogFragment.create(manager.getFragmentFactory(), activity,
                                                             ResultCodes.NEED_MORE_MAPS, new String[] {country.id});
      fragment.requireArguments().putLong(BaseRoutingErrorDialogFragment.EXTRA_DOWNLOAD_SIZE, 140000000L);
      fragment.showNow(manager, "missingMaps");

      final View root = fragment.requireDialog().getWindow().getDecorView();
      final String heading = activity.getString(R.string.download_maps);
      final ArrayList<View> matches = new ArrayList<>();
      root.findViewsWithText(matches, heading, View.FIND_VIEWS_WITH_TEXT);
      assertEquals(1, matches.size());
      assertEquals(heading, ((TextView) matches.get(0)).getText().toString());
      final TextView message = root.findViewById(R.id.tv__message);
      assertEquals(activity.getString(app.organicmaps.routing.R.string.dialog_routing_download_cross_route),
                   message.getText().toString());
    }
  }
}
