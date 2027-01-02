package app.organicmaps.car.screens.bookmarks;

import androidx.annotation.NonNull;
import androidx.annotation.StringRes;
import androidx.car.app.CarContext;
import androidx.car.app.model.Action;
import androidx.car.app.model.Header;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.ListTemplate;
import androidx.car.app.model.Row;
import androidx.car.app.model.Template;
import androidx.car.app.navigation.model.MapWithContentTemplate;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.car.R;
import app.organicmaps.car.util.UiHelpers;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.car.screens.BaseMapScreen;

class SortingScreen extends BaseMapScreen
{
  @NonNull
  private final BookmarkCategory mBookmarkCategory;

  public SortingScreen(@NonNull CarContext carContext, @NonNull OrganicMaps organicMapsContext,
                       @NonNull Renderer surfaceRenderer, @NonNull BookmarkCategory bookmarkCategory)
  {
    super(carContext, organicMapsContext, surfaceRenderer);
    mBookmarkCategory = bookmarkCategory;
  }

  @Override
  public void onResume(@NonNull LifecycleOwner owner)
  {
    super.onResume(owner);
    if (!mBookmarkCategory.exists())
      finish();
  }

  @NonNull
  @Override
  protected Template onGetTemplateImpl()
  {
    final Header header = new Header.Builder()
                              .setStartHeaderAction(Action.BACK)
                              .setTitle(getCarContext().getString(R.string.sort_bookmarks))
                              .build();
    final ListTemplate list = new ListTemplate.Builder().setHeader(header).setSingleList(createSortingTypes()).build();
    return new MapWithContentTemplate.Builder()
        .setMapController(UiHelpers.createMapController(getCarContext(), getSurfaceRenderer(), getLocationHelper()))
        .setContentTemplate(list)
        .build();
  }

  @NonNull
  private ItemList createSortingTypes()
  {
    final int[] types =
        mBookmarkCategory.getAvailableBookmarkSortingTypes(getLocationHelper().getSavedLocation() != null);
    final int saved = mBookmarkCategory.hasLastSortingType() ? mBookmarkCategory.getLastSortingType() : -1;
    final ItemList.Builder builder = new ItemList.Builder();
    builder.addItem(new Row.Builder().setTitle(getCarContext().getString(R.string.by_default)).build());
    for (int i = 0; i < types.length; ++i)
    {
      builder.addItem(new Row.Builder().setTitle(getCarContext().getString(sortingTypeToStringRes(types[i]))).build());
      if (types[i] == saved)
        builder.setSelectedIndex(i + 1);
    }
    return builder
        .setOnSelectedListener(index -> {
          if (index == 0)
            mBookmarkCategory.resetLastSortingType();
          else
            mBookmarkCategory.setLastSortingType(types[index - 1]);
          setResult(true);
          finish();
        })
        .build();
  }

  @StringRes
  private static int sortingTypeToStringRes(@BookmarkCategory.SortingType int sortingType)
  {
    return switch (sortingType)
    {
      case BookmarkCategory.SortingType.BY_TYPE -> R.string.by_type;
      case BookmarkCategory.SortingType.BY_DISTANCE -> R.string.by_distance;
      case BookmarkCategory.SortingType.BY_TIME -> R.string.by_date;
      case BookmarkCategory.SortingType.BY_NAME -> R.string.by_name;
      default -> throw new AssertionError(sortingType);
    };
  }
}
