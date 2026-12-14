package app.organicmaps.widget.placepage.sections;

import static app.organicmaps.editor.data.TimeFormatUtils.formatWeekdaysRange;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.content.res.Resources;
import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.TextView;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.content.ContextCompat;
import androidx.core.view.ViewCompat;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import androidx.core.widget.TextViewCompat;
import androidx.fragment.app.Fragment;
import androidx.lifecycle.Observer;
import androidx.lifecycle.ViewModelProvider;
import app.organicmaps.R;
import app.organicmaps.editor.data.TimeFormatUtils;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.bookmarks.data.Metadata;
import app.organicmaps.sdk.editor.OpeningHours;
import app.organicmaps.sdk.editor.data.OpeningHoursInfo;
import app.organicmaps.sdk.editor.data.Timetable;
import app.organicmaps.util.MultiTouchDelegate;
import app.organicmaps.util.UiUtils;
import app.organicmaps.widget.ExpandableSectionAccessibility;
import app.organicmaps.widget.placepage.PlacePageUtils;
import app.organicmaps.widget.placepage.PlacePageViewModel;
import java.text.DateFormat;
import java.text.DateFormatSymbols;
import java.util.Calendar;
import java.util.Date;

public class PlacePageOpeningHoursFragment extends Fragment implements Observer<MapObject>
{
  private View mFrame;
  private View mSchedulePreviewContainer;
  private View mDropdownContent;
  private TextView mTvSchedulePreviewOpenIndicator;
  private TextView mTvSchedulePreviewDescription;
  private TextView mTvSingleLineOpeningHours;
  private LinearLayout mFullWeekOpeningHours;
  private WeekScheduleBuilder mScheduleBuilder;
  private View dropDownIcon;
  private View mOhContainer;
  private boolean isOhExpanded;
  private boolean mCanExpand;
  private ExpandableSectionAccessibility mExpansionAccessibility;
  private ValueAnimator mDropdownAnimator;

  private PlacePageViewModel mViewModel;

  @Nullable
  @Override
  public View onCreateView(@NonNull LayoutInflater inflater, @Nullable ViewGroup container,
                           @Nullable Bundle savedInstanceState)
  {
    mViewModel = new ViewModelProvider(requireActivity()).get(PlacePageViewModel.class);
    return inflater.inflate(R.layout.place_page_opening_hours_fragment, container, false);
  }

  @Override
  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);
    mFrame = view;
    mFullWeekOpeningHours = view.findViewById(R.id.full_opening_hours);
    mSchedulePreviewContainer = view.findViewById(R.id.schedule_preview_container);
    mTvSchedulePreviewOpenIndicator = view.findViewById(R.id.tv__schedule_preview_open_indicator);
    mTvSchedulePreviewDescription = view.findViewById(R.id.tv__schedule_preview_description);
    mTvSingleLineOpeningHours = view.findViewById(R.id.tv__single_line_opening_hours);
    mDropdownContent = view.findViewById(R.id.dropdown_content);
    mScheduleBuilder = new WeekScheduleBuilder();
    dropDownIcon = view.findViewById(R.id.dropdown_icon);
    mDropdownContent.getLayoutParams().height = 0;
    UiUtils.hide(dropDownIcon);
    isOhExpanded = false;
    mOhContainer = mFrame.findViewById(R.id.oh_container);
    mOhContainer.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
    mOhContainer.setFocusable(false);
    ViewCompat.setScreenReaderFocusable(mSchedulePreviewContainer, true);
    mSchedulePreviewContainer.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
    mSchedulePreviewContainer.setOnClickListener(v -> expandOpeningHours());
    mExpansionAccessibility =
        new ExpandableSectionAccessibility(mSchedulePreviewContainer, () -> mCanExpand, () -> isOhExpanded);
    mExpansionAccessibility.update();
    MultiTouchDelegate.expandToMinimum((ViewGroup) mOhContainer, mSchedulePreviewContainer,
                                       Math.round(48 * getResources().getDisplayMetrics().density));
    mFullWeekOpeningHours.setOnClickListener(v -> expandOpeningHours());
    mFullWeekOpeningHours.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
    mFullWeekOpeningHours.setFocusable(false);
    ViewCompat.addAccessibilityAction(mSchedulePreviewContainer, getString(R.string.opening_hours_copy),
                                      (target, args) -> target.isEnabled() && target.performLongClick());
  }

  private void refreshOpeningHours(MapObject mapObject)
  {
    final String ohStr = mapObject.getMetadata(Metadata.MetadataType.FMD_OPEN_HOURS);
    final Timetable[] timetables = OpeningHours.nativeTimetablesFromString(ohStr);
    View.OnLongClickListener copy = v ->
    {
      PlacePageUtils.copyToClipboard(requireContext(), mOhContainer,
                                     TimeFormatUtils.formatTimetables(getResources(), ohStr, timetables));
      return true;
    };
    mOhContainer.setOnLongClickListener(copy);
    mSchedulePreviewContainer.setOnLongClickListener(copy);

    resetWeeklyViewState();

    final boolean noOhString = ohStr.isEmpty();
    final OpeningHoursInfo ohInfo = getOpeningHoursInfoFromString(ohStr);
    final boolean isEmptyTT = timetables == null || timetables.length == 0;

    refreshSchedulePreview(ohInfo);

    if (noOhString)
    {
      // no 'opening_hours' tag
      UiUtils.hide(mFrame);
    }
    else if (ohInfo == null)
    {
      // couldn't read anything from 'opening_hours' tag
      UiUtils.show(mFrame);
      UiUtils.show(mSchedulePreviewContainer);
      UiUtils.hide(mTvSchedulePreviewOpenIndicator);
      UiUtils.setTextAndShow(mTvSchedulePreviewDescription, ohStr);
    }
    else if (isEmptyTT)
    {
      // couldn't extract timetables from 'opening_hours' tag
      UiUtils.show(mFrame);
      UiUtils.setTextAndShow(mTvSingleLineOpeningHours, ohStr);
      enableDropdownContent();
    }
    else
    {
      UiUtils.show(mFrame);

      if (!ohInfo.isTwentyFourSeven) // Show whole week time table, except if it's open 24/7
      {
        UiUtils.show(mFullWeekOpeningHours);
        int currentDayOfWeek = Calendar.getInstance().get(Calendar.DAY_OF_WEEK);
        mScheduleBuilder.setTimetables(timetables, currentDayOfWeek);
        populateWeekSchedule();
        enableDropdownContent();
      }
    }
    mExpansionAccessibility.update();
  }

  private void populateWeekSchedule()
  {
    mFullWeekOpeningHours.removeAllViews();
    final LayoutInflater inflater = LayoutInflater.from(requireContext());
    for (final WeekScheduleBuilder.WeekScheduleData schedule : mScheduleBuilder.getWeekSchedule())
    {
      final View row = inflater.inflate(R.layout.place_page_opening_hours_item, mFullWeekOpeningHours, false);
      bindScheduleRow(row, schedule);
      mFullWeekOpeningHours.addView(row);
    }
  }

  private void bindScheduleRow(@NonNull View row, @NonNull WeekScheduleBuilder.WeekScheduleData schedule)
  {
    final TextView weekdays = row.findViewById(R.id.tv__opening_hours_weekdays);
    final TextView openTime = row.findViewById(R.id.tv__opening_hours_time);

    final int style = schedule.isBold ? R.style.MwmTextAppearance_PlacePage : R.style.MwmTextAppearance_Body3;
    TextViewCompat.setTextAppearance(weekdays, style);
    TextViewCompat.setTextAppearance(openTime, style);

    weekdays.setText(formatWeekdaysRange(schedule.startWeekDay, schedule.endWeekDay));
    openTime.setText(formatOpenTime(schedule));
    ViewCompat.setScreenReaderFocusable(row, true);
  }

  @NonNull
  private String formatOpenTime(@NonNull WeekScheduleBuilder.WeekScheduleData schedule)
  {
    final Resources res = getResources();
    if (schedule.isClosed)
      return res.getString(R.string.day_off);
    if (schedule.timetable.isFullday)
      return res.getString(R.string.editor_time_allday);

    final String shifts =
        schedule.timetable.formatOpenShifts("\n", res.getString(R.string.noon), res.getString(R.string.midnight));
    return shifts.isEmpty() ? res.getString(R.string.day_off) : shifts;
  }

  private void expandOpeningHours()
  {
    if (!mCanExpand)
      return;
    if (mDropdownAnimator != null)
      mDropdownAnimator.cancel();

    int targetHeight, startHeight;
    if (!isOhExpanded)
    {
      UiUtils.show(mDropdownContent);
      startHeight = 0;
      targetHeight = measureDropdownContentHeight();
      dropDownIcon.animate().rotation(-180f).setDuration(200).start();
      isOhExpanded = true;
    }
    else
    {
      startHeight = measureDropdownContentHeight();
      targetHeight = 0;
      dropDownIcon.animate().rotation(0f).setDuration(200).start();
      isOhExpanded = false;
    }
    mExpansionAccessibility.update();
    mDropdownContent.setImportantForAccessibility(isOhExpanded ? View.IMPORTANT_FOR_ACCESSIBILITY_AUTO
                                                               : View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
    mDropdownContent.getLayoutParams().height = startHeight;
    final ValueAnimator va = ValueAnimator.ofInt(startHeight, targetHeight);
    va.setDuration(200);
    va.addUpdateListener(animation -> {
      mDropdownContent.getLayoutParams().height = (int) animation.getAnimatedValue();
      mDropdownContent.requestLayout();
      requestParentLayout();
    });
    // Snap to wrap_content once expanded: the measured height can fall short and there is no inner scroll.
    if (isOhExpanded)
      va.addListener(new AnimatorListenerAdapter() {
        private boolean mCancelled;
        @Override
        public void onAnimationCancel(Animator animation)
        {
          mCancelled = true;
        }
        @Override
        public void onAnimationEnd(Animator animation)
        {
          if (!mCancelled && isOhExpanded)
            setDropdownContentWrapHeight();
        }
      });
    mDropdownAnimator = va;
    va.start();
  }

  private void setDropdownContentWrapHeight()
  {
    mDropdownContent.getLayoutParams().height = ViewGroup.LayoutParams.WRAP_CONTENT;
    mDropdownContent.requestLayout();
    requestParentLayout();
  }

  private void requestParentLayout()
  {
    if (mFrame.getParent() instanceof View)
      ((View) mFrame.getParent()).requestLayout();
  }

  @Override
  public void onStart()
  {
    super.onStart();
    mViewModel.getMapObject().observe(requireActivity(), this);
  }

  @Override
  public void onStop()
  {
    super.onStop();
    mViewModel.getMapObject().removeObserver(this);
  }

  @Override
  public void onChanged(@Nullable MapObject mapObject)
  {
    if (mapObject != null)
      refreshOpeningHours(mapObject);
  }
  private void resetWeeklyViewState()
  {
    mCanExpand = false;
    mOhContainer.setOnClickListener(null);
    mOhContainer.setClickable(false);
    if (!isOhExpanded)
    {
      dropDownIcon.setRotation(0f);
    }

    UiUtils.hide(dropDownIcon);
    UiUtils.hide(mDropdownContent);
    mDropdownContent.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
    UiUtils.hide(mTvSingleLineOpeningHours);
    UiUtils.hide(mFullWeekOpeningHours);
    mFullWeekOpeningHours.removeAllViews();
  }

  private void enableDropdownContent()
  {
    mCanExpand = true;
    UiUtils.show(mDropdownContent);
    UiUtils.show(dropDownIcon);
    mOhContainer.setOnClickListener((v) -> expandOpeningHours());
    mOhContainer.setFocusable(false);
    mDropdownContent.setImportantForAccessibility(isOhExpanded ? View.IMPORTANT_FOR_ACCESSIBILITY_AUTO
                                                               : View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);

    if (isOhExpanded)
      setDropdownContentWrapHeight();
  }

  // Measure at the dropdown's own width so multi-line shifts wrap exactly as they render.
  private int measureDropdownContentHeight()
  {
    final int width = mDropdownContent.getWidth() > 0 ? mDropdownContent.getWidth() : mFrame.getWidth();
    mDropdownContent.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                             View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED));
    return mDropdownContent.getMeasuredHeight();
  }

  private OpeningHoursInfo getOpeningHoursInfoFromString(String ohStr)
  {
    final long currentTime = System.currentTimeMillis() / 1000L;
    return OpeningHours.nativeGetOpeningHoursInfoFromString(ohStr, currentTime);
  }

  private void refreshSchedulePreview(OpeningHoursInfo ohInfo)
  {
    final long currentTime = System.currentTimeMillis() / 1000L;

    if (ohInfo == null)
    {
      UiUtils.hide(mSchedulePreviewContainer);
      return;
    }

    UiUtils.show(mSchedulePreviewContainer);

    if (ohInfo.isTwentyFourSeven)
    {
      UiUtils.setTextAndShow(mTvSchedulePreviewOpenIndicator, getString(R.string.twentyfour_seven));
      mTvSchedulePreviewOpenIndicator.setTextColor(ContextCompat.getColor(requireContext(), R.color.base_green));
      UiUtils.hide(mTvSchedulePreviewDescription);
    }
    else if (ohInfo.state == OpeningHoursInfo.RuleState.Open)
    {
      String descriptionString;

      if (ohInfo.nextTimeClosed == OpeningHoursInfo.TIME_NEVER) // Will stay open forever
        descriptionString = "";
      else
      {
        final long timeLeftMinutes = (ohInfo.nextTimeClosed - currentTime) / 60;

        Date closeDate = new Date(ohInfo.nextTimeClosed * 1000L);
        DateFormat dateFormat = android.text.format.DateFormat.getTimeFormat(requireContext());

        if (timeLeftMinutes < 3 * 60) // Less than 3 hours
          descriptionString = getString(R.string.closes_in, getTimeIntervalString(timeLeftMinutes)) + " • "
                            + dateFormat.format(closeDate);
        else if (timeLeftMinutes < 24 * 60) // Less than 24 hours
          descriptionString = getString(R.string.closes_at, dateFormat.format(closeDate));
        else
          descriptionString = "";
      }

      UiUtils.setTextAndShow(mTvSchedulePreviewOpenIndicator, getString(R.string.editor_time_open));
      mTvSchedulePreviewOpenIndicator.setTextColor(ContextCompat.getColor(requireContext(), R.color.base_green));

      UiUtils.setTextAndHideIfEmpty(mTvSchedulePreviewDescription, descriptionString);
    }
    else // ohInfo.state == OpeningHoursInfo.RuleState.Closed
    {
      String descriptionString;

      if (ohInfo.nextTimeOpen == OpeningHoursInfo.TIME_NEVER) // Will stay closed forever
        descriptionString = "";
      else
      {
        final long timeLeftMinutes = (ohInfo.nextTimeOpen - currentTime) / 60;

        final Calendar nowCal = Calendar.getInstance();

        Calendar openCal = Calendar.getInstance();
        openCal.setTimeInMillis(ohInfo.nextTimeOpen * 1000L);

        Date openDate = new Date(ohInfo.nextTimeOpen * 1000L);
        DateFormat dateFormat = android.text.format.DateFormat.getTimeFormat(requireContext());

        boolean willOpenToday = nowCal.get(Calendar.DAY_OF_YEAR) == openCal.get(Calendar.DAY_OF_YEAR)
                             && nowCal.get(Calendar.YEAR) == openCal.get(Calendar.YEAR);

        if (timeLeftMinutes < 3 * 60) // Less than 3 hours
          descriptionString = getString(R.string.opens_in, getTimeIntervalString(timeLeftMinutes)) + " • "
                            + dateFormat.format(openDate);
        else if (willOpenToday) // Today
          descriptionString = getString(R.string.opens_at, dateFormat.format(openDate));
        else if (timeLeftMinutes < 24 * 60) // Less than 24 hours
          descriptionString = getString(R.string.opens_tomorrow_at, dateFormat.format(openDate));
        else if (timeLeftMinutes < 7 * 24 * 60) // Less than 1 week
        {
          final int openDay = openCal.get(Calendar.DAY_OF_WEEK);
          final String openDayName = DateFormatSymbols.getInstance().getWeekdays()[openDay];
          descriptionString = getString(R.string.opens_dayoftheweek_at, openDayName, dateFormat.format(openDate));
        }
        else
          descriptionString = "";
      }

      UiUtils.setTextAndShow(mTvSchedulePreviewOpenIndicator, getString(R.string.closed_now));
      mTvSchedulePreviewOpenIndicator.setTextColor(ContextCompat.getColor(requireContext(), R.color.base_red));

      UiUtils.setTextAndHideIfEmpty(mTvSchedulePreviewDescription, descriptionString);
    }
  }

  private String getTimeIntervalString(long minutes)
  {
    if (minutes >= 60)
    {
      if (minutes % 60 != 0)
      {
        return String.format("%d %s %d %s", minutes / 60, getString(R.string.hour), minutes % 60,
                             getString(R.string.minute));
      }
      else
      {
        return String.format("%d %s", minutes / 60, getString(R.string.hour));
      }
    }
    else
    {
      return String.format("%d %s", minutes % 60, getString(R.string.minute));
    }
  }
}
