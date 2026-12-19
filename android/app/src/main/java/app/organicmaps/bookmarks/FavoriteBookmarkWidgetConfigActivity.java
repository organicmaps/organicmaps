package app.organicmaps.bookmarks;

import android.appwidget.AppWidgetManager;
import android.content.Intent;
import android.os.Bundle;
import android.view.View;
import android.widget.RadioGroup;
import android.widget.TextView;
import androidx.activity.OnBackPressedCallback;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AppCompatActivity;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.MwmApplication;
import app.organicmaps.R;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.bookmarks.data.BookmarkInfo;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import app.organicmaps.sdk.content.DataSource;
import app.organicmaps.sdk.util.log.Logger;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

public class FavoriteBookmarkWidgetConfigActivity extends AppCompatActivity
{
  private static final String TAG = FavoriteBookmarkWidgetConfigActivity.class.getSimpleName();

  private int mAppWidgetId = AppWidgetManager.INVALID_APPWIDGET_ID;
  private RadioGroup mTapActionGroup;
  private TextView mSelectTextView;
  private RecyclerView mCategoriesRecyclerView;
  private RecyclerView mBookmarksRecyclerView;

  @Nullable
  private BookmarkCategory mCurrentCategory;
  private boolean mShowingCategories = true;
  private boolean mWaitingForBookmarks = false;

  private final BookmarkManager.BookmarksLoadingListener mBookmarksLoadingListener =
      new BookmarkManager.BookmarksLoadingListener() {
        @Override
        public void onBookmarksLoadingFinished()
        {
          if (!mWaitingForBookmarks)
            return;
          mWaitingForBookmarks = false;
          BookmarkManager.INSTANCE.removeLoadingListener(this);
          loadCategories();
        }
      };

  @Override
  protected void onCreate(@Nullable Bundle savedInstanceState)
  {
    super.onCreate(savedInstanceState);
    setContentView(R.layout.activity_widget_config);

    mTapActionGroup = findViewById(R.id.tap_action_group);
    mSelectTextView = findViewById(R.id.select_text);
    mCategoriesRecyclerView = findViewById(R.id.categories_recycler);
    mBookmarksRecyclerView = findViewById(R.id.bookmarks_recycler);
    final View backButton = findViewById(R.id.back_button);

    mCategoriesRecyclerView.setLayoutManager(new LinearLayoutManager(this));
    mBookmarksRecyclerView.setLayoutManager(new LinearLayoutManager(this));
    getOnBackPressedDispatcher().addCallback(this, new OnBackPressedCallback(true) {
      @Override
      public void handleOnBackPressed()
      {
        if (!mShowingCategories)
        {
          loadCategories();
        }
        else
        {
          setResult(RESULT_CANCELED);
          finish();
        }
      }
    });
    backButton.setOnClickListener(v -> getOnBackPressedDispatcher().onBackPressed());

    setResult(RESULT_CANCELED);

    final Intent intent = getIntent();
    final Bundle extras = intent != null ? intent.getExtras() : null;
    if (extras != null)
    {
      mAppWidgetId = extras.getInt(AppWidgetManager.EXTRA_APPWIDGET_ID, AppWidgetManager.INVALID_APPWIDGET_ID);
    }

    if (mAppWidgetId == AppWidgetManager.INVALID_APPWIDGET_ID)
    {
      finish();
      return;
    }

    final MwmApplication app = MwmApplication.from(this);
    if (!app.getOrganicMaps().arePlatformAndCoreInitialized())
    {
      try
      {
        app.initOrganicMaps();
      }
      catch (IOException e)
      {
        Logger.e(TAG, "Failed to initialize app", e);
        finish();
        return;
      }
    }

    if (!BookmarkManager.INSTANCE.areBookmarksLoaded())
    {
      mWaitingForBookmarks = true;
      BookmarkManager.INSTANCE.addLoadingListener(mBookmarksLoadingListener);
    }
    else
    {
      loadCategories();
    }
  }

  @Override
  protected void onDestroy()
  {
    if (mWaitingForBookmarks)
    {
      mWaitingForBookmarks = false;
      BookmarkManager.INSTANCE.removeLoadingListener(mBookmarksLoadingListener);
    }
    super.onDestroy();
  }

  private void loadCategories()
  {
    mShowingCategories = true;
    mBookmarksRecyclerView.setVisibility(View.GONE);
    mCategoriesRecyclerView.setVisibility(View.VISIBLE);
    mSelectTextView.setText(R.string.select_list);

    final List<BookmarkCategory> nonEmptyCategories = new ArrayList<>();
    for (BookmarkCategory category : BookmarkManager.INSTANCE.getCategories())
    {
      if (category.getBookmarksCount() > 0)
        nonEmptyCategories.add(category);
    }

    final BookmarkWidgetCategoriesAdapter adapter = new BookmarkWidgetCategoriesAdapter(this, nonEmptyCategories);
    adapter.setOnClickListener((view, category) -> {
      mCurrentCategory = category;
      showBookmarksForCategory(category);
    });
    mCategoriesRecyclerView.setAdapter(adapter);
  }

  private void showBookmarksForCategory(@NonNull BookmarkCategory category)
  {
    mShowingCategories = false;
    mCategoriesRecyclerView.setVisibility(View.GONE);
    mBookmarksRecyclerView.setVisibility(View.VISIBLE);
    mSelectTextView.setText(R.string.select_bookmark);

    final DataSource<BookmarkCategory> dataSource = new DataSource<>() {
      @Override
      public BookmarkCategory getData()
      {
        return category;
      }

      @Override
      public void invalidate()
      {}
    };

    final BookmarkListAdapter adapter = new BookmarkListAdapter(dataSource);
    adapter.setOnClickListener((view, position) -> {
      final Object item = adapter.getItem(position);
      if (item instanceof BookmarkInfo bookmarkInfo && mCurrentCategory != null)
      {
        final boolean routeTo = mTapActionGroup.getCheckedRadioButtonId() == R.id.rb_route_to;
        FavoriteBookmarkWidget.saveBookmarkPref(this, mAppWidgetId, bookmarkInfo, mCurrentCategory, routeTo);

        final AppWidgetManager appWidgetManager = AppWidgetManager.getInstance(this);
        if (appWidgetManager != null)
          FavoriteBookmarkWidget.updateWidget(this, appWidgetManager, mAppWidgetId);

        final Intent resultValue = new Intent();
        resultValue.putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, mAppWidgetId);
        setResult(RESULT_OK, resultValue);
        finish();
      }
    });

    mBookmarksRecyclerView.setAdapter(adapter);
  }
}
