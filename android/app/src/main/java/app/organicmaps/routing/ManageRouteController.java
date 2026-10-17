package app.organicmaps.routing;

import static androidx.recyclerview.widget.ItemTouchHelper.DOWN;
import static androidx.recyclerview.widget.ItemTouchHelper.UP;

import android.content.Context;
import android.view.View;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.recyclerview.widget.ConcatAdapter;
import androidx.recyclerview.widget.ItemTouchHelper;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.routing.FollowedTrackInfo;
import app.organicmaps.sdk.routing.RouteMarkData;
import app.organicmaps.sdk.routing.RouteMarkType;
import app.organicmaps.sdk.routing.RoutingController;

public class ManageRouteController implements ManageRouteAdapter.ManageRouteListener
{
  private final View mContainer;
  private final Context mContext;
  private final RecyclerView.Adapter<?> mHeaderAdapter;
  private ManageRouteAdapter mManageRouteAdapter;
  private ItemTouchHelper mTouchHelper;
  // Panel edits are ignored until the drag's deferred drop is committed or abandoned.
  private boolean mDragInProgress;
  private long mRouteRevision;
  private final ManageRouteCallback mCallback;

  public interface ManageRouteCallback
  {
    void onAddStop();
    void onOpenRouteSearch();
  }

  public ManageRouteController(@NonNull View container, @NonNull RecyclerView.Adapter<?> headerAdapter,
                               @NonNull ManageRouteCallback callback)
  {
    mContainer = container;
    mContext = container.getContext();
    mHeaderAdapter = headerAdapter;
    mCallback = callback;
    initViews();
  }

  private void initViews()
  {
    RecyclerView manageRouteList = mContainer.findViewById(R.id.manage_route_list);
    LinearLayoutManager layoutManager = new LinearLayoutManager(mContext);
    manageRouteList.setLayoutManager(layoutManager);
    mManageRouteAdapter = new ManageRouteAdapter(mContext, new RouteMarkData[0], this);
    updateRoutePoints();
    manageRouteList.addItemDecoration(new RoundedSectionItemDecoration(mContext, mManageRouteAdapter));
    manageRouteList.addItemDecoration(new SectionDividerItemDecoration(mContext, mManageRouteAdapter));
    manageRouteList.setAdapter(new ConcatAdapter(mHeaderAdapter, mManageRouteAdapter));
    mTouchHelper = new ItemTouchHelper(new ManageRouteItemTouchHelperCallback(mManageRouteAdapter, this));
    mTouchHelper.attachToRecyclerView(manageRouteList);
    manageRouteList.addItemDecoration(new RoutePointsConnectorItemDecoration(mContext, mManageRouteAdapter));
  }

  private boolean isReordering()
  {
    return mDragInProgress;
  }

  private void onRouteOrderChanged()
  {
    // Only indices cross JNI. The native marks own the callbacks and recovery metadata.
    final int[] order = mManageRouteAdapter.getRoutePointPermutation();
    if (order != null)
      RoutingController.get().reorderRoutePoints(mRouteRevision, order);
    // A rebuild advances the revision. A rejected edit may leave stale rows.
    refresh();
  }

  public void refresh()
  {
    if (isReordering())
      return;
    // Keep the adapter and touch helper attached so route changes retain the list's scroll position.
    updateRoutePoints();
  }

  private void updateRoutePoints()
  {
    final RoutingController routing = RoutingController.get();
    final FollowedTrackInfo track = routing.getFollowedTrackInfo();
    if (track == null)
    {
      mRouteRevision = routing.getRouteRevision();
      mManageRouteAdapter.setRoutePoints(routing.getRoutePoints());
    }
    else
      mManageRouteAdapter.setTrackPoints(track);
  }

  @Override
  public void startDrag(RecyclerView.ViewHolder viewHolder)
  {
    if (!isReordering() && viewHolder.getBindingAdapterPosition() != RecyclerView.NO_POSITION)
      mTouchHelper.startDrag(viewHolder);
  }
  @Override
  public void onRoutePointDeleted(RecyclerView.ViewHolder viewHolder)
  {
    final int position = viewHolder.getBindingAdapterPosition();
    // Positions are invalid until the layout following a complete adapter refresh.
    if (position == RecyclerView.NO_POSITION || isReordering())
      return;
    final RouteMarkData point = mManageRouteAdapter.getRoutePointAt(position);
    RoutingController.get().removeStop(point.mPointType, point.mIntermediateIndex);
  }
  @Override
  public void onAddStopButtonClicked()
  {
    if (!isReordering())
      mCallback.onAddStop();
  }
  @Override
  public void onRoutePointClicked(int position)
  {
    if (position == RecyclerView.NO_POSITION || isReordering())
      return;
    RoutingController.get().waitForPoiReplacement(mManageRouteAdapter.getRoutePointAt(position));
    mCallback.onOpenRouteSearch();
  }

  @Override
  public void onPartialSlotClicked(@NonNull RouteMarkType type)
  {
    RoutingController.get().waitForPoiPick(type);
    mCallback.onOpenRouteSearch();
  }

  private static class ManageRouteItemTouchHelperCallback extends ItemTouchHelper.Callback
  {
    private final ManageRouteAdapter mManageRouteAdapter;
    private final ManageRouteController mController;
    @Nullable
    private RecyclerView.ViewHolder mDraggedHolder;
    private int mDragGeneration;

    public ManageRouteItemTouchHelperCallback(ManageRouteAdapter adapter, ManageRouteController controller)
    {
      mController = controller;
      mManageRouteAdapter = adapter;
    }
    @Override
    public int getMovementFlags(@NonNull RecyclerView recyclerView, @NonNull RecyclerView.ViewHolder viewHolder)
    {
      // Only route-point rows (ManageRouteAdapter inside the ConcatAdapter) are draggable; chart header is not.
      // instanceof is robust against transient binding-adapter resolution inside ConcatAdapter.
      if (!(viewHolder instanceof ManageRouteAdapter.ManageRouteViewHolder))
        return 0;
      if (mManageRouteAdapter.getRoutePoints().size() < 2)
        return 0;
      // Enable up & down dragging. No left-right swiping is enabled.
      return makeMovementFlags(UP | DOWN, 0);
    }
    @Override
    public boolean canDropOver(@NonNull RecyclerView recyclerView, @NonNull RecyclerView.ViewHolder current,
                               @NonNull RecyclerView.ViewHolder target)
    {
      if (!(target instanceof ManageRouteAdapter.ManageRouteViewHolder))
        return false;
      final int pos = target.getBindingAdapterPosition();
      return pos >= 0 && pos < mManageRouteAdapter.getItemCount() - 1;
    }
    @Override
    public void onSelectedChanged(@Nullable RecyclerView.ViewHolder viewHolder, int actionState)
    {
      if (viewHolder != null && actionState == ItemTouchHelper.ACTION_STATE_DRAG)
      {
        mDraggedHolder = viewHolder;
        ++mDragGeneration;
        // Re-grabbing a recovering row continues the staged edit until its latest drop commits.
        mController.mDragInProgress = true;
        viewHolder.itemView.setTranslationX(-10f);
        viewHolder.itemView.setTranslationZ(6f);
      }
      super.onSelectedChanged(viewHolder, actionState);
    }

    @Override
    public boolean isLongPressDragEnabled()
    {
      return false;
    }

    @Override
    public boolean isItemViewSwipeEnabled()
    {
      return false;
    }

    @Override
    public boolean onMove(@NonNull RecyclerView recyclerView, @NonNull RecyclerView.ViewHolder viewHolder,
                          @NonNull RecyclerView.ViewHolder target)
    {
      mManageRouteAdapter.moveRoutePoint(viewHolder, target);
      return true;
    }

    @Override
    public void onSwiped(@NonNull RecyclerView.ViewHolder viewHolder, int direction)
    {}

    @Override
    public void clearView(@NonNull RecyclerView recyclerView, @NonNull RecyclerView.ViewHolder viewHolder)
    {
      super.clearView(recyclerView, viewHolder);
      viewHolder.itemView.setTranslationX(0f);
      viewHolder.itemView.setTranslationZ(0f);
      if (mDraggedHolder != viewHolder)
        return;
      mDraggedHolder = null;
      // Wait until the layout finishes. A re-grab continues the same edit.
      final int generation = mDragGeneration;
      recyclerView.post(() -> {
        if (generation != mDragGeneration)
          return;
        mController.mDragInProgress = false;
        if (!recyclerView.isAttachedToWindow() || !RoutingController.get().isPlanning())
          return;
        mController.onRouteOrderChanged();
      });
    }
  }
}
