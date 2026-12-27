package app.organicmaps.editor;

import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.webkit.WebView;
import android.widget.TextView;
import androidx.annotation.DrawableRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmFragment;
import app.organicmaps.sdk.editor.OpeningHours;
import app.organicmaps.sdk.util.Constants;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.util.Graphics;
import app.organicmaps.util.InputUtils;
import app.organicmaps.util.UiUtils;
import com.google.android.material.textfield.TextInputEditText;

public class AdvancedTimetableFragment extends BaseMwmFragment implements View.OnClickListener, TimetableProvider
{
  private boolean mIsExampleShown;
  private TextInputEditText mInput;
  private WebView mExample;
  private TextView mExamplesTitle;
  private View mSave;
  @Nullable
  private String mInitTimetables;

  @Nullable
  @Override
  public View onCreateView(@NonNull LayoutInflater inflater, ViewGroup container, Bundle savedInstanceState)
  {
    return inflater.inflate(R.layout.fragment_timetable_advanced, container, false);
  }

  @Override
  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);
    initViews(view);
    mInput.setText(mInitTimetables);
    mInput.requestFocus();
    InputUtils.showKeyboard(mInput);
    showExample(false);
  }

  private void initViews(View view)
  {
    view.findViewById(R.id.examples).setOnClickListener(this);
    mInput = view.findViewById(R.id.et__timetable);
    mExample = view.findViewById(R.id.wv__examples);
    mExample.getSettings().setJavaScriptEnabled(true);
    mExample.loadUrl(Constants.Url.OPENING_HOURS_MANUAL);
    mExamplesTitle = view.findViewById(R.id.tv__examples_title);
    setTextChangedListener();
  }

  private void showExample(boolean show)
  {
    mIsExampleShown = show;
    if (mIsExampleShown)
    {
      UiUtils.show(mExample);
      setExampleDrawables(R.drawable.ic_type_text, R.drawable.ic_expand_less);
    }
    else
    {
      UiUtils.hide(mExample);
      setExampleDrawables(R.drawable.ic_type_text, R.drawable.ic_expand_more);
    }
  }

  private void setExampleDrawables(@DrawableRes int left, @DrawableRes int right)
  {
    mExamplesTitle.setCompoundDrawablesRelativeWithIntrinsicBounds(
        Graphics.tint(requireActivity(), left, androidx.appcompat.R.attr.colorAccent), null,
        Graphics.tint(requireActivity(), right, androidx.appcompat.R.attr.colorAccent), null);
  }

  @Override
  public void onClick(View v)
  {
    if (v.getId() == R.id.examples)
      showExample(!mIsExampleShown);
  }

  @Nullable
  @Override
  public String getTimetables()
  {
    return mInput.getText().toString();
  }

  @Override
  public void setTimetables(@Nullable String timetables)
  {
    mInitTimetables = timetables;
  }

  @Override
  public void onDestroyView()
  {
    super.onDestroyView();
    // Validation belongs to this draft. The editor toolbar outlives the timetable view.
    mSave.setEnabled(true);
    mSave = null;
    mInput = null;
    mExample = null;
    mExamplesTitle = null;
  }

  private void setTextChangedListener()
  {
    final TimetableContainerFragment container = (TimetableContainerFragment) requireParentFragment();
    mSave = container.requireParentFragment().requireView().findViewById(R.id.save);
    mInput.addTextChangedListener(new StringUtils.SimpleTextWatcher() {
      @Override
      public void onTextChanged(CharSequence s, int start, int before, int count)
      {
        final String timetable = s.toString();
        mSave.setEnabled(OpeningHours.nativeIsTimetableStringValid(timetable));
        container.onTimetableChanged(timetable);
      }
    });
  }
}
