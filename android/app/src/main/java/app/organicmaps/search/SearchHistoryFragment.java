package app.organicmaps.search;

import android.os.Bundle;
import android.view.View;
import androidx.annotation.LayoutRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.view.ViewCompat;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmRecyclerFragment;
import app.organicmaps.sdk.search.SearchRecents;

public class SearchHistoryFragment extends BaseMwmRecyclerFragment<SearchHistoryAdapter>
{
  private final Runnable mHistoryChanged = this::updateHistory;

  private void updateHistory()
  {
    getAdapter().notifyDataSetChanged();
    showPlaceholder(getAdapter().getItemCount() == 0);
  }

  @NonNull
  @Override
  protected SearchHistoryAdapter createAdapter()
  {
    return new SearchHistoryAdapter(((SearchFragment) requireParentFragment()).requireController());
  }

  @Override
  protected @LayoutRes int getLayoutRes()
  {
    return R.layout.fragment_search_base;
  }

  @Override
  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);
    ViewCompat.setOnApplyWindowInsetsListener(getRecyclerView(), null);
    requirePlaceholder().setContent(R.string.search_history_title, R.string.search_history_text);
    ((SearchFragment) requireParentFragment()).setRecyclerScrollListener(getRecyclerView());

    SearchRecents.refresh();
    updateHistory();
    SearchRecents.addChangeListener(mHistoryChanged);
  }

  @Override
  public void onDestroyView()
  {
    SearchRecents.removeChangeListener(mHistoryChanged);
    super.onDestroyView();
  }
}
