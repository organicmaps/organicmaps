package app.organicmaps.car.screens.bookmarks;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockConstruction;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import androidx.car.app.AppManager;
import androidx.car.app.OnDoneCallback;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.ListTemplate;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Template;
import androidx.car.app.navigation.model.MapController;
import androidx.car.app.navigation.model.MapWithContentTemplate;
import androidx.car.app.testing.TestCarContext;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.car.util.UiHelpers;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.location.LocationHelper;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(shadows = SortingScreenTest.Sdk.class)
public class SortingScreenTest
{
  @Implements(OrganicMaps.class)
  public static class Sdk
  {
    @Implementation
    protected static void __staticInitializer__()
    {}
  }

  @Test
  public void unavailablePhoneSortShowsDefaultAndChoosingNameReturnsToBookmarks()
  {
    final var car = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
    car.overrideCarService(AppManager.class, mock(AppManager.class));
    car.getLifecycleOwner().mRegistry.setCurrentState(Lifecycle.State.RESUMED);
    final var sdk = mock(OrganicMaps.class);
    final var location = mock(LocationHelper.class);
    when(sdk.getLocationHelper()).thenReturn(location);
    final var renderer = mock(Renderer.class);
    final var category = mock(BookmarkCategory.class);
    when(category.getName()).thenReturn("Hikes");
    when(category.exists()).thenReturn(true);
    when(category.hasLastSortingType()).thenReturn(true);
    when(category.getLastSortingType()).thenReturn(BookmarkCategory.SortingType.BY_TIME);
    when(category.getAvailableBookmarkSortingTypes(false)).thenReturn(new int[] {BookmarkCategory.SortingType.BY_NAME});
    try (var helpers = mockStatic(UiHelpers.class); var loaders = mockConstruction(BookmarksLoader.class))
    {
      helpers.when(() -> UiHelpers.createMapController(car, renderer, location))
          .thenReturn(new MapController.Builder().build());
      final var screens = car.getCarService(ScreenManager.class);
      final var bookmarks = new BookmarksScreen(car, sdk, renderer, category);
      screens.push(bookmarks);
      final var loading = list(bookmarks);
      assertTrue(loading.isLoading());
      assertTrue(loading.getHeader().getEndHeaderActions().isEmpty());

      bookmarks.onBookmarksLoaded(new ItemList.Builder().build());
      list(bookmarks).getHeader().getEndHeaderActions().get(0).getOnClickDelegate().sendClick(
          mock(OnDoneCallback.class));
      final var choices = list(screens.getTop()).getSingleList();
      verify(category).getAvailableBookmarkSortingTypes(false);
      assertEquals(2, choices.getItems().size());
      assertEquals(0, choices.getSelectedIndex());
      choices.getOnSelectedDelegate().sendSelected(1, mock(OnDoneCallback.class));
      verify(category).setLastSortingType(BookmarkCategory.SortingType.BY_NAME);
      assertSame(bookmarks, screens.getTop());
      assertTrue(list(bookmarks).isLoading());
    }
  }

  @Test
  public void returningFromPhoneClosesDeletedListAndItsSortMenu()
  {
    final var car = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
    car.overrideCarService(AppManager.class, mock(AppManager.class));
    car.getLifecycleOwner().mRegistry.setCurrentState(Lifecycle.State.RESUMED);
    car.overrideCarService(ConstraintManager.class, mock(ConstraintManager.class));
    final var screens = car.getCarService(ScreenManager.class);
    final var sdk = mock(OrganicMaps.class);
    final var renderer = mock(Renderer.class);
    final var category = mock(BookmarkCategory.class);
    when(category.exists()).thenReturn(true);
    try (var loaders = mockConstruction(BookmarksLoader.class))
    {
      final var categories = new BookmarkCategoriesScreen(car, sdk, renderer);
      screens.push(categories);
      screens.push(new BookmarksScreen(car, sdk, renderer, category));
      screens.push(new SortingScreen(car, sdk, renderer, category));
      final var placeholder = new Screen(car) {
        @Override
        public Template onGetTemplate()
        {
          return new MessageTemplate.Builder("Phone").build();
        }
      };
      screens.push(placeholder);
      when(category.exists()).thenReturn(false);
      placeholder.finish();
      assertSame(categories, screens.getTop());
    }
  }

  private static ListTemplate list(Screen screen)
  {
    return (ListTemplate) ((MapWithContentTemplate) screen.onGetTemplate()).getContentTemplate();
  }
}
