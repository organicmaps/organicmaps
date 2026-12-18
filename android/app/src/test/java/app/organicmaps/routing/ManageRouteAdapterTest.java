package app.organicmaps.routing;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.notNull;
import static org.mockito.Mockito.doNothing;
import static org.mockito.Mockito.inOrder;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.spy;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.verifyNoInteractions;
import static org.mockito.Mockito.when;

import android.content.Context;
import android.content.res.Resources;
import android.content.res.TypedArray;
import android.view.View;
import android.widget.ImageView;
import android.widget.TextView;
import androidx.appcompat.content.res.AppCompatResources;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.routing.FollowedTrackInfo;
import app.organicmaps.sdk.routing.RouteMarkData;
import app.organicmaps.sdk.routing.RouteMarkType;
import app.organicmaps.util.ThemeUtils;
import java.util.List;
import org.junit.Test;
import org.mockito.ArgumentCaptor;
import org.mockito.InOrder;
import org.mockito.MockedStatic;

public class ManageRouteAdapterTest
{
  private static RouteMarkData point(String title, RouteMarkType type, int index)
  {
    return new RouteMarkData(title, "", type, index, true, false, false, index, index);
  }

  private static ManageRouteAdapter.ManageRouteViewHolder holder()
  {
    final View row = mock(View.class);
    when(row.findViewById(R.id.type_icon)).thenReturn(mock(ImageView.class));
    when(row.findViewById(R.id.title)).thenReturn(mock(TextView.class));
    when(row.findViewById(R.id.delete_icon)).thenReturn(mock(ImageView.class));
    when(row.findViewById(R.id.drag_icon)).thenReturn(mock(ImageView.class));
    return new ManageRouteAdapter.ManageRouteViewHolder(row);
  }

  private static FollowedTrackInfo track(String name, boolean reversed)
  {
    final FollowedTrackInfo track = mock(FollowedTrackInfo.class);
    when(track.getName()).thenReturn(name);
    when(track.isReversed()).thenReturn(reversed);
    return track;
  }

  private static Context trackContext()
  {
    final Context context = mock(Context.class);
    final Resources resources = mock(Resources.class);
    final TypedArray icons = mock(TypedArray.class);
    when(context.getResources()).thenReturn(resources);
    when(resources.obtainTypedArray(R.array.route_stop_icons)).thenReturn(icons);
    when(icons.length()).thenReturn(20);
    when(context.getString(R.string.navigate_track_entry)).thenReturn("Selected point");
    when(context.getString(R.string.navigate_track_start)).thenReturn("Track start");
    when(context.getString(R.string.navigate_track_section_start)).thenReturn("Section start");
    when(context.getString(R.string.navigate_track_finish)).thenReturn("Track finish");
    return context;
  }

  private static ManageRouteAdapter adapter(Context context, ManageRouteAdapter.ManageRouteListener listener)
  {
    final ManageRouteAdapter adapter = spy(new ManageRouteAdapter(context, new RouteMarkData[0], listener));
    doNothing().when(adapter).notifyDataSetChanged();
    return adapter;
  }

  @Test
  public void trackPlanHasThreeFixedRows()
  {
    final ManageRouteAdapter adapter = adapter(trackContext(), mock(ManageRouteAdapter.ManageRouteListener.class));
    adapter.setTrackPoints(track("Ridge", false));

    assertEquals(3, adapter.getItemCount());
    final List<RouteMarkData> rows = adapter.getRoutePoints();
    assertEquals(List.of(RouteMarkType.Start, RouteMarkType.Intermediate, RouteMarkType.Finish),
                 rows.stream().map(p -> p.mPointType).toList());
    assertTrue(rows.get(0).mIsMyPosition);
    assertEquals("Ridge", rows.get(1).mTitle);
    assertEquals("Track finish", rows.get(2).mTitle);
  }

  @Test
  public void unnamedReversedTrackDistinguishesEntryAndDestination()
  {
    final ManageRouteAdapter adapter = adapter(trackContext(), mock(ManageRouteAdapter.ManageRouteListener.class));
    final FollowedTrackInfo secondSection = track("", true);
    when(secondSection.endsAtGap()).thenReturn(true);
    adapter.setTrackPoints(secondSection);
    assertEquals(List.of("Selected point", "Section start"),
                 adapter.getRoutePoints().subList(1, 3).stream().map(p -> p.mTitle).toList());
  }

  @Test
  public void trackRowsCannotBeMovedDeletedOrClicked()
  {
    final ManageRouteAdapter.ManageRouteListener listener = mock(ManageRouteAdapter.ManageRouteListener.class);
    final ManageRouteAdapter adapter = adapter(trackContext(), listener);
    adapter.setTrackPoints(track("Ridge", false));
    try (MockedStatic<ThemeUtils> theme = mockStatic(ThemeUtils.class);
         MockedStatic<AppCompatResources> drawables = mockStatic(AppCompatResources.class))
    {
      for (int position = 0; position < 3; ++position)
      {
        final ManageRouteAdapter.ManageRouteViewHolder holder = holder();
        adapter.onBindViewHolder(holder, position);
        verify(holder.mImageViewDelete).setVisibility(View.GONE);
        verify(holder.mImageViewDrag).setVisibility(View.GONE);
        // The listener makes a real view clickable again, so it must come first.
        final InOrder order = inOrder(holder.itemView);
        final ArgumentCaptor<View.OnClickListener> click = ArgumentCaptor.forClass(View.OnClickListener.class);
        order.verify(holder.itemView).setOnClickListener(click.capture());
        order.verify(holder.itemView).setClickable(false);
        click.getValue().onClick(holder.itemView);
      }
    }
    verifyNoInteractions(listener);
  }

  @Test
  public void routePointsLeaveTheTrackMode()
  {
    final ManageRouteAdapter adapter = adapter(trackContext(), mock(ManageRouteAdapter.ManageRouteListener.class));
    adapter.setTrackPoints(track("Ridge", false));
    adapter.setRoutePoints(
        new RouteMarkData[] {point("Start", RouteMarkType.Start, 0), point("Finish", RouteMarkType.Finish, 0)});
    assertEquals(3, adapter.getItemCount());
    try (MockedStatic<ThemeUtils> theme = mockStatic(ThemeUtils.class);
         MockedStatic<AppCompatResources> drawables = mockStatic(AppCompatResources.class))
    {
      final ManageRouteAdapter.ManageRouteViewHolder holder = holder();
      adapter.onBindViewHolder(holder, 0);
      verify(holder.mImageViewDrag).setVisibility(View.VISIBLE);
      verify(holder.mImageViewDelete).setVisibility(View.VISIBLE);
      verify(holder.itemView).setClickable(true);
      verify(holder.itemView).setOnClickListener(notNull());
    }
    adapter.setRoutePoints(new RouteMarkData[] {point("Start", RouteMarkType.Start, 0)});
    assertEquals(2, adapter.getItemCount());
  }

  @Test
  public void everyRealPointHasADeleteButtonThatReportsItsRow()
  {
    final RouteMarkData start = point("Start", RouteMarkType.Start, 0);
    final RouteMarkData finish = point("Finish", RouteMarkType.Finish, 0);
    // A complete route, a plan with only the start, and a plan with only the finish.
    final RouteMarkData[][] plans = {{start, finish}, {start}, {finish}};
    final boolean[][] deletable = {{true, true}, {true, false}, {false, true}};
    try (MockedStatic<ThemeUtils> theme = mockStatic(ThemeUtils.class);
         MockedStatic<AppCompatResources> drawables = mockStatic(AppCompatResources.class))
    {
      for (int plan = 0; plan < plans.length; ++plan)
      {
        final ManageRouteAdapter.ManageRouteListener listener = mock(ManageRouteAdapter.ManageRouteListener.class);
        final ManageRouteAdapter adapter = new ManageRouteAdapter(mock(Context.class), plans[plan], listener);
        for (int position = 0; position < 2; ++position)
        {
          final ManageRouteAdapter.ManageRouteViewHolder holder = holder();
          adapter.onBindViewHolder(holder, position);
          if (!deletable[plan][position])
          {
            verify(holder.mImageViewDelete).setVisibility(View.GONE);
            continue;
          }
          verify(holder.mImageViewDelete).setVisibility(View.VISIBLE);
          final ArgumentCaptor<View.OnClickListener> click = ArgumentCaptor.forClass(View.OnClickListener.class);
          verify(holder.mImageViewDelete).setOnClickListener(click.capture());
          click.getValue().onClick(holder.mImageViewDelete);
          verify(listener).onRoutePointDeleted(holder);
        }
      }
    }
  }

  @Test
  public void nonAdjacentMovesPreservePointSnapshotsAndUseCurrentRowRoles()
  {
    final int[][] moves = {{0, 3}, {3, 0}, {1, 3}, {3, 1}};
    final List<List<String>> orders = List.of(List.of("B", "C", "D", "A"), List.of("D", "A", "B", "C"),
                                              List.of("A", "C", "D", "B"), List.of("A", "D", "B", "C"));
    for (int caseIndex = 0; caseIndex < moves.length; ++caseIndex)
    {
      final int[] move = moves[caseIndex];
      final RouteMarkData[] points = {point("A", RouteMarkType.Start, 0), point("B", RouteMarkType.Intermediate, 0),
                                      point("C", RouteMarkType.Intermediate, 1), point("D", RouteMarkType.Finish, 0)};
      final ManageRouteAdapter adapter =
          spy(new ManageRouteAdapter(mock(Context.class), points, mock(ManageRouteAdapter.ManageRouteListener.class)));
      doNothing().when(adapter).notifyItemMoved(anyInt(), anyInt());

      final RecyclerView.ViewHolder source = mock(RecyclerView.ViewHolder.class);
      final RecyclerView.ViewHolder target = mock(RecyclerView.ViewHolder.class);
      when(source.getBindingAdapterPosition()).thenReturn(move[0]);
      when(target.getBindingAdapterPosition()).thenReturn(move[1]);
      adapter.moveRoutePoint(source, target);

      assertEquals(orders.get(caseIndex), adapter.getRoutePoints().stream().map(p -> p.mTitle).toList());
      assertEquals(RouteMarkType.Start, adapter.getRoutePointType(0));
      assertEquals(RouteMarkType.Finish, adapter.getRoutePointType(3));
      for (int index = 1; index < 3; ++index)
      {
        assertEquals(RouteMarkType.Intermediate, adapter.getRoutePointType(index));
      }
      assertSame(points[move[0]], adapter.getRoutePoints().get(move[1]));
      verify(adapter).notifyItemMoved(move[0], move[1]);
    }
  }

  @Test
  public void allSupportedStopIndicesBindWithoutReadingBeyondTheIconArray()
  {
    final Context context = mock(Context.class);
    final Resources resources = mock(Resources.class);
    when(context.getResources()).thenReturn(resources);
    final TypedArray icons = mock(TypedArray.class);
    when(icons.length()).thenReturn(20);
    when(resources.obtainTypedArray(R.array.route_stop_icons)).thenReturn(icons);
    when(icons.getResourceId(anyInt(), anyInt())).thenAnswer(call -> {
      final int index = call.getArgument(0);
      if (index < 0 || index >= 20)
        throw new ArrayIndexOutOfBoundsException(index);
      return index == 19 ? R.drawable.route_point_20 : R.drawable.route_point_01;
    });
    final ManageRouteAdapter.ManageRouteViewHolder holder = holder();
    final RouteMarkData[] points = new RouteMarkData[102];
    points[0] = point("Start", RouteMarkType.Start, 0);
    for (int i = 1; i <= 100; ++i)
      points[i] = point("Stop " + i, RouteMarkType.Intermediate, i - 1);
    points[101] = point("Finish", RouteMarkType.Finish, 0);
    final ManageRouteAdapter adapter =
        new ManageRouteAdapter(context, points, mock(ManageRouteAdapter.ManageRouteListener.class));

    try (MockedStatic<ThemeUtils> theme = mockStatic(ThemeUtils.class);
         MockedStatic<AppCompatResources> drawables = mockStatic(AppCompatResources.class))
    {
      for (int index = 0; index < 100; ++index)
      {
        drawables.clearInvocations();
        adapter.onBindViewHolder(holder, index + 1);
        final int expected = index >= 19 ? R.drawable.route_point_20 : R.drawable.route_point_01;
        drawables.verify(() -> AppCompatResources.getDrawable(context, expected));
      }
      verify(icons, times(100)).recycle();
    }
  }

  @Test
  public void movedRowsBindTheirCurrentEndpointAndStopIcons()
  {
    final Context context = mock(Context.class);
    final Resources resources = mock(Resources.class);
    final TypedArray icons = mock(TypedArray.class);
    when(context.getResources()).thenReturn(resources);
    when(resources.obtainTypedArray(R.array.route_stop_icons)).thenReturn(icons);
    when(icons.length()).thenReturn(20);
    when(icons.getResourceId(0, R.drawable.route_point_20)).thenReturn(R.drawable.route_point_01);
    when(icons.getResourceId(1, R.drawable.route_point_20)).thenReturn(R.drawable.route_point_02);
    final RouteMarkData start = point("A", RouteMarkType.Start, 0);
    final ManageRouteAdapter adapter = spy(new ManageRouteAdapter(
        context,
        new RouteMarkData[] {start, point("B", RouteMarkType.Intermediate, 0),
                             point("C", RouteMarkType.Intermediate, 1), point("D", RouteMarkType.Finish, 0)},
        mock(ManageRouteAdapter.ManageRouteListener.class)));
    doNothing().when(adapter).notifyItemMoved(anyInt(), anyInt());
    final RecyclerView.ViewHolder source = mock(RecyclerView.ViewHolder.class);
    final RecyclerView.ViewHolder target = mock(RecyclerView.ViewHolder.class);
    when(source.getBindingAdapterPosition()).thenReturn(0);
    when(target.getBindingAdapterPosition()).thenReturn(2);
    adapter.moveRoutePoint(source, target);
    try (MockedStatic<ThemeUtils> theme = mockStatic(ThemeUtils.class);
         MockedStatic<AppCompatResources> drawables = mockStatic(AppCompatResources.class))
    {
      final int[] expected = {R.drawable.route_point_start, R.drawable.route_point_01, R.drawable.route_point_02,
                              R.drawable.route_point_finish};
      for (int i = 0; i < expected.length; ++i)
      {
        drawables.clearInvocations();
        adapter.onBindViewHolder(holder(), i);
        final int icon = expected[i];
        drawables.verify(() -> AppCompatResources.getDrawable(context, icon));
      }
    }
    assertSame(start, adapter.getRoutePoints().get(2));
    assertEquals(RouteMarkType.Start, start.mPointType);
  }
}
