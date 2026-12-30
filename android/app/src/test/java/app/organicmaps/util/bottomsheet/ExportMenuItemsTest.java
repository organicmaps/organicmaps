package app.organicmaps.util.bottomsheet;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.when;

import app.organicmaps.R;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.bookmarks.data.FileType;
import java.util.ArrayList;
import java.util.List;
import org.junit.Test;

public class ExportMenuItemsTest
{
  @Test
  public void areaOnlyListsOfferKmzAndGeoJson()
  {
    List<FileType> selected = new ArrayList<>();
    final var category = mock(BookmarkCategory.class);
    when(category.getAreasCount()).thenReturn(1);
    List<MenuBottomSheetItem> items = ExportMenuItems.create(category, selected::add);

    assertEquals(2, items.size());
    assertEquals(R.string.export_file, items.get(0).titleRes);
    assertEquals(R.string.export_file_geojson, items.get(1).titleRes);
    for (MenuBottomSheetItem item : items)
      item.onClickListener.onClick();
    assertEquals(List.of(FileType.Kml, FileType.GeoJson), selected);
  }

  @Test
  public void singleTracksAndMixedListsOfferAllFormats()
  {
    final var category = mock(BookmarkCategory.class);
    when(category.getAreasCount()).thenReturn(1);
    when(category.getBookmarksCount()).thenReturn(1);
    checkAllFormats(category);
    when(category.getBookmarksCount()).thenReturn(0);
    when(category.getTracksCount()).thenReturn(1);
    checkAllFormats(category);
    checkAllFormats(null);
  }

  private void checkAllFormats(BookmarkCategory category)
  {
    List<FileType> selected = new ArrayList<>();
    for (MenuBottomSheetItem item : ExportMenuItems.create(category, selected::add))
      item.onClickListener.onClick();
    assertEquals(List.of(FileType.Kml, FileType.Gpx, FileType.GeoJson), selected);
  }
}
