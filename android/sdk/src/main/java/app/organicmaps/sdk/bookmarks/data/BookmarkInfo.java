package app.organicmaps.sdk.bookmarks.data;

import androidx.annotation.ColorInt;
import androidx.annotation.IntRange;
import androidx.annotation.Keep;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.util.Distance;
import app.organicmaps.sdk.util.GeoUtils;

// Called from JNI.
@Keep
@SuppressWarnings("unused")
public class BookmarkInfo
{
  private long mCategoryId;
  private final long mBookmarkId;
  @NonNull
  private String mTitle;
  @NonNull
  private final String mDescription;
  @NonNull
  private final String mFeatureType;
  @NonNull
  private Icon mIcon;
  private final double mMerX;
  private final double mMerY;
  private final double mScale;
  @NonNull
  private final String mAddress;
  @NonNull
  private final ParcelablePointD mLatLonPoint;

  // Called from JNI.
  @Keep
  @SuppressWarnings("unused")
  private BookmarkInfo(@IntRange(from = 0) long categoryId, @IntRange(from = 0) long bookmarkId, @NonNull String title,
                       @NonNull String description, @NonNull String featureType, @ColorInt int color, int iconType,
                       @NonNull ParcelablePointD coords, double scale, @NonNull String address)
  {
    mCategoryId = categoryId;
    mBookmarkId = bookmarkId;
    mTitle = title;
    mDescription = description;
    mFeatureType = featureType;
    mIcon = new Icon(color, iconType);
    mMerX = coords.x;
    mMerY = coords.y;
    mScale = scale;
    mAddress = address;
    mLatLonPoint = GeoUtils.toLatLon(mMerX, mMerY);
  }

  public long getCategoryId()
  {
    return mCategoryId;
  }

  public long getBookmarkId()
  {
    return mBookmarkId;
  }

  public DistanceAndAzimut getDistanceAndAzimuth(double cLat, double cLon, double north)
  {
    return Framework.nativeGetDistanceAndAzimuth(mMerX, mMerY, cLat, cLon, north);
  }

  @NonNull
  public String getFeatureType()
  {
    return mFeatureType;
  }

  @NonNull
  public String getName()
  {
    return mTitle;
  }

  @NonNull
  public Icon getIcon()
  {
    return mIcon;
  }

  @NonNull
  public Distance getDistance(double latitude, double longitude, double v)
  {
    return getDistanceAndAzimuth(latitude, longitude, v).getDistance();
  }

  public double getMerX()
  {
    return mMerX;
  }

  public double getMerY()
  {
    return mMerY;
  }

  public double getLat()
  {
    return mLatLonPoint.x;
  }

  public double getLon()
  {
    return mLatLonPoint.y;
  }

  public double getScale()
  {
    return mScale;
  }

  @NonNull
  public String getAddress()
  {
    return mAddress;
  }

  @NonNull
  public String getDescription()
  {
    return mDescription;
  }

  public void update(@NonNull String name, @Nullable Icon icon, @NonNull String description)
  {
    if (icon == null)
      icon = getIcon();

    if (!name.equals(getName()) || !icon.equals(getIcon()) || !description.equals(getDescription()))
      Bookmark.nativeUpdateParams(getBookmarkId(), name, icon.argb(), description);
    mIcon = icon;
    mTitle = name;
  }

  public void changeCategory(@IntRange(from = 0) long newCategoryId)
  {
    BookmarkManager.INSTANCE.moveBookmark(mBookmarkId, newCategoryId);
    mCategoryId = newCategoryId;
  }
}
