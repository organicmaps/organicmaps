package app.organicmaps.search;

import android.os.Bundle;
import android.view.View;
import androidx.annotation.NonNull;
import androidx.core.view.ViewCompat;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmRecyclerFragment;
import app.organicmaps.sdk.search.DisplayedCategories;

public class SearchCategoriesFragment
    extends BaseMwmRecyclerFragment<CategoriesAdapter> implements CategoriesAdapter.CategoriesUiListener
{
  @Override
  public void onViewCreated(View view, Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);
    ViewCompat.setOnApplyWindowInsetsListener(getRecyclerView(), null);
    getAdapter().updateCategories(this);

    ((SearchFragment) getParentFragment()).setRecyclerScrollListener(getRecyclerView());
  }

  @NonNull
  @Override
  protected CategoriesAdapter createAdapter()
  {
    return new CategoriesAdapter(this);
  }

  @Override
  protected int getLayoutRes()
  {
    return R.layout.fragment_search_categories;
  }

  @Override
  public void onSearchCategorySelected(@NonNull DisplayedCategories.Query query)
  {
    ((CategoriesAdapter.CategoriesUiListener) requireParentFragment()).onSearchCategorySelected(query);
  }
}
