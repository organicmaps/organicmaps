package app.organicmaps.bookmarks;

import android.content.Context;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.adapter.OnItemClickListener;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import java.util.List;

public class BookmarkWidgetCategoriesAdapter extends RecyclerView.Adapter<BookmarkWidgetCategoriesAdapter.ViewHolder>
{
  @NonNull
  private final Context mContext;
  @NonNull
  private final List<BookmarkCategory> mCategories;
  @Nullable
  private OnItemClickListener<BookmarkCategory> mClickListener;

  public BookmarkWidgetCategoriesAdapter(@NonNull Context context, @NonNull List<BookmarkCategory> categories)
  {
    mContext = context;
    mCategories = categories;
  }

  public void setOnClickListener(@Nullable OnItemClickListener<BookmarkCategory> listener)
  {
    mClickListener = listener;
  }

  @NonNull
  @Override
  public ViewHolder onCreateViewHolder(@NonNull ViewGroup parent, int viewType)
  {
    final View view = LayoutInflater.from(mContext).inflate(R.layout.item_widget_list, parent, false);
    return new ViewHolder(view);
  }

  @Override
  public void onBindViewHolder(@NonNull ViewHolder holder, int position)
  {
    final BookmarkCategory category = mCategories.get(position);
    holder.mCategoryName.setText(category.getName());
    final int count = category.getBookmarksCount();
    final String bookmarkText = mContext.getResources().getQuantityString(R.plurals.bookmarks_places, count, count);
    holder.mBookmarkCount.setText(bookmarkText);
    holder.itemView.setOnClickListener(v -> {
      if (mClickListener != null)
        mClickListener.onItemClick(v, category);
    });
  }

  @Override
  public int getItemCount()
  {
    return mCategories.size();
  }

  public static class ViewHolder extends RecyclerView.ViewHolder
  {
    @NonNull
    final TextView mCategoryName;
    @NonNull
    final TextView mBookmarkCount;

    public ViewHolder(@NonNull View itemView)
    {
      super(itemView);
      mCategoryName = itemView.findViewById(R.id.name);
      mBookmarkCount = itemView.findViewById(R.id.size);
    }
  }
}
