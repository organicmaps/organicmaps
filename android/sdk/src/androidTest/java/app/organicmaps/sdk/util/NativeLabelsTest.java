package app.organicmaps.sdk.util;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotEquals;

import android.content.Context;
import androidx.test.platform.app.InstrumentationRegistry;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import org.junit.Test;

public class NativeLabelsTest
{
  private final Context mContext = InstrumentationRegistry.getInstrumentation().getTargetContext();

  private void assertLabelsResolve(String... keys)
  {
    for (String key : keys)
      assertNotEquals(key, 0, Utils.getStringIdByKey(mContext, key));
  }

  @Test
  public void roadWarnings()
  {
    assertLabelsResolve("road_warning_toll", "road_warning_ferry", "road_warning_unpaved", "road_warning_steps",
                        "road_warning_gate", "road_warning_lift_gate", "type.highway.path.difficult",
                        "type.highway.path.expert");
  }

  @Test
  public void bookmarkSortSections()
  {
    assertLabelsResolve("bookmarks", "tracks_title", "areas_title", "week_ago_sorttype", "month_ago_sorttype",
                        "moremonth_ago_sorttype", "moreyear_ago_sorttype", "near_me_sorttype", "others_sorttype",
                        "hotels", "animals", "buildings", "category_entertainment", "money", "food_places",
                        "fuel_places", "medicine", "mountains", "museums", "parks", "parkings", "religious_places",
                        "shops", "tourist_places", "swim_places", "category_water");
  }

  @Test
  public void missingLabelOnWorkerReturnsKey() throws Exception
  {
    final String key = "missing_sort_label";
    final var lookup = new FutureTask<>(() -> Utils.getStringValueByKey(mContext, key));
    new Thread(lookup).start();
    assertEquals(key, lookup.get(5, TimeUnit.SECONDS));
  }
}
