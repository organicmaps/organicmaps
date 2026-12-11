package app.organicmaps.sdk;

import androidx.annotation.Keep;
import androidx.annotation.NonNull;

/** Immutable visible map object. Its opaque ID must only be used with selectAccessibleMapObject(). */
@Keep
public final class MapAccessibleObject
{
  // Keep in sync with Framework::AccessibleMapObject::Kind.
  public static final int FEATURE = 0;
  public static final int BOOKMARK = 1;
  public static final int TRACK = 2;
  public static final int ALTERNATIVE = 3;
  public static final int SEARCH_RESULT = 4;
  public static final int MY_POSITION = 5;
  public static final int BUILDING = 6;
  public static final int LINE = 7;
  public static final int AREA = 8;
  public final long mId;
  public final int mKind;
  @NonNull
  public final String mTitle;
  @NonNull
  public final String mCategory;
  public final float mLeft;
  public final float mTop;
  public final float mRight;
  public final float mBottom;
  public final double mLat;
  public final double mLon;
  public final boolean mSelected;

  public MapAccessibleObject(long id, int kind, @NonNull String title, @NonNull String category, float left, float top,
                             float right, float bottom, double lat, double lon, boolean selected)
  {
    mId = id;
    mKind = kind;
    mTitle = title;
    mCategory = category;
    mLeft = left;
    mTop = top;
    mRight = right;
    mBottom = bottom;
    mLat = lat;
    mLon = lon;
    mSelected = selected;
  }
}
