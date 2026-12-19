package app.organicmaps.sdk.bookmarks.data;

import androidx.annotation.Keep;
import androidx.annotation.NonNull;
import java.util.ArrayList;
import java.util.List;

// Used by JNI.
@Keep
@SuppressWarnings("unused")
public class SortedBlock
{
  @NonNull
  private final String mName;
  @NonNull
  private final List<Long> mBookmarkIds;
  @NonNull
  private final List<Long> mTrackIds;
  @NonNull
  private final List<Long> mAreaIds;

  public SortedBlock(@NonNull String name, @NonNull long[] bookmarkIds, @NonNull long[] trackIds,
                     @NonNull long[] areaIds)
  {
    if ((bookmarkIds.length > 0 ? 1 : 0) + (trackIds.length > 0 ? 1 : 0) + (areaIds.length > 0 ? 1 : 0) != 1)
      throw new IllegalArgumentException("A sorted block holds exactly one kind of items: " + name);
    mName = name;
    mBookmarkIds = toList(bookmarkIds);
    mTrackIds = toList(trackIds);
    mAreaIds = toList(areaIds);
  }

  @NonNull
  private static List<Long> toList(@NonNull long[] ids)
  {
    final List<Long> list = new ArrayList<>(ids.length);
    for (long id : ids)
      list.add(id);
    return list;
  }

  @NonNull
  public String getName()
  {
    return mName;
  }

  @SuppressWarnings("AssignmentOrReturnOfFieldWithMutableType")
  @NonNull
  public List<Long> getBookmarkIds()
  {
    return mBookmarkIds;
  }

  @SuppressWarnings("AssignmentOrReturnOfFieldWithMutableType")
  @NonNull
  public List<Long> getTrackIds()
  {
    return mTrackIds;
  }

  @SuppressWarnings("AssignmentOrReturnOfFieldWithMutableType")
  @NonNull
  public List<Long> getAreaIds()
  {
    return mAreaIds;
  }

  public boolean isEmpty()
  {
    return mBookmarkIds.isEmpty() && mTrackIds.isEmpty() && mAreaIds.isEmpty();
  }
}
