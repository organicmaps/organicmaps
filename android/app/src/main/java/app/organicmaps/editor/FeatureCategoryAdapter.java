package app.organicmaps.editor;

import android.text.method.LinkMovementMethod;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;
import androidx.annotation.NonNull;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.editor.data.FeatureCategory;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.widget.recycler.DividerBehavior;
import com.google.android.material.textfield.TextInputEditText;

public class FeatureCategoryAdapter extends RecyclerView.Adapter<RecyclerView.ViewHolder>
{
  private static final int TYPE_CATEGORY = 0;
  private static final int TYPE_FOOTER = 1;
  private static final int TYPE_SECTION = 2;

  private FeatureCategory[] mCategories;
  private FeatureCategory[] mRecentCategories;
  private final FeatureCategoryFragment mFragment;

  public interface FooterListener
  {
    void onNoteTextChanged(String newText);
    void onSendNoteClicked();
  }

  public FeatureCategoryAdapter(@NonNull FeatureCategoryFragment host, @NonNull FeatureCategory[] categories,
                                @NonNull FeatureCategory[] recentCategories)
  {
    mFragment = host;
    mCategories = categories;
    mRecentCategories = recentCategories;
  }

  public void setCategories(@NonNull FeatureCategory[] categories, @NonNull FeatureCategory[] recentCategories)
  {
    mCategories = categories;
    mRecentCategories = recentCategories;
    notifyDataSetChanged();
  }

  @Override
  public int getItemViewType(int position)
  {
    if (position == getItemCount() - 1)
      return TYPE_FOOTER;
    if (mRecentCategories.length > 0 && (position == 0 || position == mRecentCategories.length + 1))
      return TYPE_SECTION;
    return TYPE_CATEGORY;
  }

  @Override
  public RecyclerView.ViewHolder onCreateViewHolder(ViewGroup parent, int viewType)
  {
    final LayoutInflater inflater = LayoutInflater.from(parent.getContext());
    return switch (viewType)
    {
      case TYPE_CATEGORY -> new FeatureViewHolder(inflater.inflate(R.layout.item_feature_category, parent, false));
      case TYPE_FOOTER ->
        new FooterViewHolder(inflater.inflate(R.layout.item_feature_category_footer, parent, false), mFragment);
      case TYPE_SECTION -> new SectionHeaderViewHolder(inflater.inflate(R.layout.item_category_title, parent, false));
      default -> throw new AssertionError(viewType);
    };
  }

  @Override
  public void onBindViewHolder(@NonNull RecyclerView.ViewHolder holder, int position)
  {
    if (holder instanceof FooterViewHolder footer)
      footer.bind(mFragment.getPendingNoteText());
    else if (holder instanceof SectionHeaderViewHolder header)
      header.bind(position == 0);
    else
    {
      final int recent = mRecentCategories.length;
      final FeatureCategory category = recent == 0        ? mCategories[position]
                                     : position <= recent ? mRecentCategories[position - 1]
                                                          : mCategories[position - recent - 2];
      ((FeatureViewHolder) holder).bind(category);
    }
  }

  @Override
  public int getItemCount()
  {
    // When recent categories are shown, each section has a heading.
    return mCategories.length + (mRecentCategories.length == 0 ? 0 : mRecentCategories.length + 2) + 1;
  }

  private class FeatureViewHolder extends RecyclerView.ViewHolder implements DividerBehavior
  {
    private FeatureCategory mCategory;

    FeatureViewHolder(@NonNull View itemView)
    {
      super(itemView);
      itemView.setOnClickListener(v -> mFragment.selectCategory(mCategory));
    }

    void bind(@NonNull FeatureCategory category)
    {
      mCategory = category;
      ((TextView) itemView).setText(category.getLocalizedTypeName());
    }

    @Override
    public boolean skipDivider()
    {
      return true;
    }
  }

  private static class SectionHeaderViewHolder extends RecyclerView.ViewHolder implements DividerBehavior
  {
    @NonNull
    private final TextView mTitle;

    SectionHeaderViewHolder(@NonNull View itemView)
    {
      super(itemView);
      mTitle = itemView.findViewById(R.id.text);
    }

    void bind(boolean isRecentHeader)
    {
      if (isRecentHeader)
        mTitle.setText(R.string.editor_add_select_category_recent_subtitle);
      else
        mTitle.setText(R.string.editor_add_select_category_all_subtitle);
    }

    @Override
    public boolean useFullWidthDivider()
    {
      return true;
    }
  }

  static class FooterViewHolder extends RecyclerView.ViewHolder implements DividerBehavior
  {
    private final TextInputEditText mNoteEditText;
    private final View mSendNoteButton;

    FooterViewHolder(@NonNull View itemView, @NonNull FooterListener listener)
    {
      super(itemView);
      TextView categoryUnsuitableText = itemView.findViewById(R.id.editor_category_unsuitable_text);
      categoryUnsuitableText.setMovementMethod(LinkMovementMethod.getInstance());
      mNoteEditText = itemView.findViewById(R.id.note_edit_text);
      mSendNoteButton = itemView.findViewById(R.id.send_note_button);
      mSendNoteButton.setOnClickListener(v -> listener.onSendNoteClicked());
      mNoteEditText.addTextChangedListener(new StringUtils.SimpleTextWatcher() {
        @Override
        public void onTextChanged(CharSequence s, int start, int before, int count)
        {
          final String str = s.toString();
          listener.onNoteTextChanged(str);
          mSendNoteButton.setEnabled(!str.trim().isEmpty());
        }
      });
    }

    void bind(String pendingNoteText)
    {
      if (!mNoteEditText.getText().toString().equals(pendingNoteText))
      {
        mNoteEditText.setText(pendingNoteText);
        if (pendingNoteText != null)
          mNoteEditText.setSelection(pendingNoteText.length());
      }
      mSendNoteButton.setEnabled(pendingNoteText != null && !pendingNoteText.trim().isEmpty());
    }

    @Override
    public boolean skipDivider()
    {
      return true;
    }
  }
}
