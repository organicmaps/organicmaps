package app.organicmaps.routing;

import android.annotation.SuppressLint;
import android.content.Context;
import android.content.res.TypedArray;
import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.ImageView;
import android.widget.TextView;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.appcompat.content.res.AppCompatResources;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.routing.FollowedTrackInfo;
import app.organicmaps.sdk.routing.RouteMarkData;
import app.organicmaps.sdk.routing.RouteMarkType;
import app.organicmaps.sdk.util.Assert;
import app.organicmaps.util.ThemeUtils;
import app.organicmaps.util.UiUtils;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Objects;

public class ManageRouteAdapter extends RecyclerView.Adapter<RecyclerView.ViewHolder>
{
  private final Context mContext;
  private final ArrayList<RouteMarkData> mRoutePoints;
  private final ManageRouteListener mManageRouteListener;
  private boolean mTrackRoute;
  private static final int TYPE_POINT = 0;
  static final int TYPE_ADD_BUTTON = 1;
  public interface ManageRouteListener
  {
    void startDrag(RecyclerView.ViewHolder viewHolder);
    boolean movePoint(int from, int to);
    void onRoutePointDeleted(RecyclerView.ViewHolder viewHolder);
    void onAddStopButtonClicked();
    void onRoutePointClicked(int position);
    void onPartialSlotClicked(@NonNull RouteMarkType type);
    void onPartialSlotReplaceClicked(@NonNull RouteMarkType realType);
  }

  private boolean isPartial()
  {
    return mRoutePoints.size() < 2;
  }

  public ManageRouteAdapter(Context context, RouteMarkData[] routeMarkData, ManageRouteListener listener)
  {
    mContext = context;
    mRoutePoints = new ArrayList<>(Arrays.asList(routeMarkData));
    mManageRouteListener = listener;
  }

  @SuppressLint("ClickableViewAccessibility")
  @NonNull
  @Override
  public RecyclerView.ViewHolder onCreateViewHolder(@NonNull ViewGroup parent, int viewType)
  {
    final LayoutInflater inflater = LayoutInflater.from(parent.getContext());
    if (viewType == TYPE_ADD_BUTTON)
      return new AddStopViewHolder(inflater.inflate(R.layout.manage_route_add_stop_item, parent, false));

    final var holder = new ManageRouteViewHolder(inflater.inflate(R.layout.manage_route_list_item, parent, false));
    holder.mImageViewDrag.setOnTouchListener((v, event) -> {
      if (event.getAction() == MotionEvent.ACTION_DOWN)
      {
        mManageRouteListener.startDrag(holder);
        return true;
      }
      return false;
    });
    holder.itemView.setAccessibilityDelegate(new View.AccessibilityDelegate() {
      @Override
      public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfo info)
      {
        super.onInitializeAccessibilityNodeInfo(host, info);
        final int position = holder.getBindingAdapterPosition();
        if (position == RecyclerView.NO_POSITION || mTrackRoute || isPartial())
          return;
        if (position > 0)
          info.addAction(
              new AccessibilityNodeInfo.AccessibilityAction(R.id.move_up, mContext.getText(R.string.move_up)));
        if (position < mRoutePoints.size() - 1)
          info.addAction(
              new AccessibilityNodeInfo.AccessibilityAction(R.id.move_down, mContext.getText(R.string.move_down)));
      }

      @Override
      public boolean performAccessibilityAction(View host, int action, Bundle args)
      {
        if (action != R.id.move_up && action != R.id.move_down)
          return super.performAccessibilityAction(host, action, args);
        final int from = holder.getBindingAdapterPosition();
        final int to = from + (action == R.id.move_up ? -1 : 1);
        if (from == RecyclerView.NO_POSITION || mTrackRoute || isPartial() || to < 0 || to >= mRoutePoints.size())
          return false;
        return mManageRouteListener.movePoint(from, to);
      }
    });
    return holder;
  }

  @Override
  public int getItemViewType(int position)
  {
    if (isPartial())
      return TYPE_POINT;
    return (position == mRoutePoints.size()) ? TYPE_ADD_BUTTON : TYPE_POINT;
  }

  @Override
  public void onBindViewHolder(@NonNull RecyclerView.ViewHolder holder, int position)
  {
    if (holder instanceof AddStopViewHolder)
    {
      holder.itemView.setOnClickListener(v -> mManageRouteListener.onAddStopButtonClicked());
      return;
    }
    final var pointHolder = (ManageRouteViewHolder) holder;

    pointHolder.mImageViewDelete.setOnClickListener(v -> mManageRouteListener.onRoutePointDeleted(pointHolder));
    if (isPartial())
    {
      bindPartialSlot(pointHolder, position);
      return;
    }

    bindPoint(pointHolder, mRoutePoints.get(position));
    UiUtils.showIf(!mTrackRoute, pointHolder.mImageViewDrag, pointHolder.mImageViewDelete);
    pointHolder.itemView.setOnClickListener(v -> {
      if (!mTrackRoute)
        mManageRouteListener.onRoutePointClicked(pointHolder.getBindingAdapterPosition());
    });
    // After the listener, which makes the view clickable: a recycled track row must not show a ripple.
    pointHolder.itemView.setClickable(!mTrackRoute);
  }

  private void bindPoint(ManageRouteViewHolder pointHolder, RouteMarkData point)
  {
    final int iconId;
    final String role;
    switch (point.mPointType)
    {
    case Start:
      role = mContext.getString(R.string.choose_start_location);
      iconId = !isPartial() && point.mIsMyPosition ? R.drawable.ic_location_arrow_blue : R.drawable.route_point_start;
      break;
    case Intermediate:
      role = mTrackRoute ? mContext.getString(R.string.navigate_track_entry)
                         : mContext.getString(R.string.transit_waypoint_label, point.mIntermediateIndex + 1);
      TypedArray iconArray = mContext.getResources().obtainTypedArray(R.array.route_stop_icons);
      // The last item is the generic marker for stops beyond the numbered drawables.
      final int stopIndex = Math.min(point.mIntermediateIndex, iconArray.length() - 1);
      iconId = iconArray.getResourceId(stopIndex, R.drawable.route_point_20);
      iconArray.recycle();
      break;
    case Finish:
      role = mContext.getString(R.string.choose_destination);
      iconId = R.drawable.route_point_finish;
      break;
    default: throw new AssertionError(point.mPointType);
    }
    pointHolder.mImageViewIcon.setImageDrawable(AppCompatResources.getDrawable(mContext, iconId));
    final String title =
        point.mIsMyPosition ? mContext.getString(app.organicmaps.sdk.R.string.core_my_position) : point.mTitle;
    pointHolder.mImageViewIcon.setContentDescription(Objects.equals(role, title) ? null : role);
    pointHolder.mTextViewTitle.setText(title);
    if (!mTrackRoute)
    {
      final String target = title == null || title.isEmpty() ? role : title;
      pointHolder.mImageViewDelete.setContentDescription(
          mContext.getString(R.string.comma_separated_pair, mContext.getText(R.string.delete), target));
    }
    pointHolder.mTextViewTitle.setTextColor(ThemeUtils.getColor(mContext, android.R.attr.textColorPrimary));
  }

  private void bindPartialSlot(@NonNull ManageRouteViewHolder pointHolder, int position)
  {
    final RouteMarkType slotType = (position == 0) ? RouteMarkType.Start : RouteMarkType.Finish;
    final boolean isPlaceholder = mRoutePoints.isEmpty() || mRoutePoints.get(0).mPointType != slotType;
    UiUtils.hide(pointHolder.mImageViewDrag);
    UiUtils.showIf(!isPlaceholder, pointHolder.mImageViewDelete);
    if (isPlaceholder)
    {
      final boolean start = slotType == RouteMarkType.Start;
      pointHolder.mImageViewIcon.setImageDrawable(AppCompatResources.getDrawable(
          mContext, start ? R.drawable.route_point_start : R.drawable.route_point_finish));
      pointHolder.mImageViewIcon.setContentDescription(null);
      pointHolder.mTextViewTitle.setText(mContext.getString(start ? R.string.p2p_from_here : R.string.p2p_to_here));
      pointHolder.mTextViewTitle.setTextColor(ThemeUtils.getColor(mContext, android.R.attr.textColorSecondary));
      pointHolder.itemView.setOnClickListener(v -> mManageRouteListener.onPartialSlotClicked(slotType));
    }
    else
    {
      bindPoint(pointHolder, mRoutePoints.get(0));
      pointHolder.itemView.setOnClickListener(v -> mManageRouteListener.onPartialSlotReplaceClicked(slotType));
    }
  }

  @Override
  public int getItemCount()
  {
    if (isPartial())
      return 2;
    return mTrackRoute ? mRoutePoints.size() : mRoutePoints.size() + 1;
  }

  void moveRoutePoint(int from, int to)
  {
    if (from == to)
      return;
    mRoutePoints.add(to, mRoutePoints.remove(from));
    updateRoutePointsData();
    notifyItemMoved(from, to);
  }

  private void updateRoutePointsData()
  {
    Assert.debug(mRoutePoints.size() >= 2, "There must be at least two route points");

    mRoutePoints.get(0).mPointType = RouteMarkType.Start;
    mRoutePoints.get(mRoutePoints.size() - 1).mPointType = RouteMarkType.Finish;
    for (int pos = 1; pos < mRoutePoints.size() - 1; pos++)
    {
      mRoutePoints.get(pos).mPointType = RouteMarkType.Intermediate;
      mRoutePoints.get(pos).mIntermediateIndex = pos - 1;
    }
  }

  public ArrayList<RouteMarkData> getRoutePoints()
  {
    return mRoutePoints;
  }

  @NonNull
  public RouteMarkData getRoutePointAt(int position)
  {
    return mRoutePoints.get(isPartial() ? 0 : position);
  }

  // Resync the existing adapter with the native route points, keeping the same adapter/touch-helper instances.
  public void setRoutePoints(@NonNull RouteMarkData[] routePoints)
  {
    final boolean rebind = !mTrackRoute && !isPartial() && mRoutePoints.size() == routePoints.length;
    mTrackRoute = false;
    mRoutePoints.clear();
    mRoutePoints.addAll(Arrays.asList(routePoints));
    // Keep the moved row and its accessibility focus through the route rebuild.
    if (rebind)
      notifyItemRangeChanged(0, routePoints.length, routePoints);
    else
      notifyDataSetChanged();
  }

  public void setTrackPoints(@NonNull FollowedTrackInfo track)
  {
    mTrackRoute = true;
    mRoutePoints.clear();
    mRoutePoints.add(trackRow(null, RouteMarkType.Start, true));
    final String trackName = track.getName();
    mRoutePoints.add(trackRow(trackName.isEmpty() ? mContext.getString(R.string.navigate_track_entry) : trackName,
                              RouteMarkType.Intermediate, false));
    mRoutePoints.add(
        trackRow(mContext.getString(RoutePointLabels.trackDestination(track)), RouteMarkType.Finish, false));
    notifyDataSetChanged();
  }

  @NonNull
  private static RouteMarkData trackRow(@Nullable String title, @NonNull RouteMarkType type, boolean isMyPosition)
  {
    return new RouteMarkData(title, null, type, 0, true, isMyPosition, false, 0, 0);
  }

  static class ManageRouteViewHolder extends RecyclerView.ViewHolder
  {
    @NonNull
    public final ImageView mImageViewIcon;

    @NonNull
    public final TextView mTextViewTitle;

    @NonNull
    public final ImageView mImageViewDelete;

    @NonNull
    public final ImageView mImageViewDrag;

    ManageRouteViewHolder(@NonNull View itemView)
    {
      super(itemView);
      mImageViewIcon = itemView.findViewById(R.id.type_icon);
      mTextViewTitle = itemView.findViewById(R.id.title);
      mImageViewDelete = itemView.findViewById(R.id.delete_icon);
      mImageViewDrag = itemView.findViewById(R.id.drag_icon);
    }
  }

  static class AddStopViewHolder extends RecyclerView.ViewHolder
  {
    AddStopViewHolder(@NonNull View itemView)
    {
      super(itemView);
    }
  }
}
