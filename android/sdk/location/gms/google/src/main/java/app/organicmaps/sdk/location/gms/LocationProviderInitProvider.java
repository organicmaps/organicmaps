package app.organicmaps.sdk.location.gms;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import app.organicmaps.sdk.location.GmsLocationProviderRegistry;

/** Register the optional GMS backend before the host initializes the SDK in Application.onCreate(). */
public final class LocationProviderInitProvider extends ContentProvider
{
  @Override
  public boolean onCreate()
  {
    GmsLocationProviderRegistry.register(new GmsLocationProviderFactoryImpl());
    return true;
  }

  // Startup only. This provider serves no data.
  @Nullable
  @Override
  public Cursor query(@NonNull Uri uri, @Nullable String[] projection, @Nullable String selection,
                      @Nullable String[] selectionArgs, @Nullable String sortOrder)
  {
    return null;
  }

  @Nullable
  @Override
  public String getType(@NonNull Uri uri)
  {
    return null;
  }

  @Nullable
  @Override
  public Uri insert(@NonNull Uri uri, @Nullable ContentValues values)
  {
    return null;
  }

  @Override
  public int delete(@NonNull Uri uri, @Nullable String selection, @Nullable String[] selectionArgs)
  {
    return 0;
  }

  @Override
  public int update(@NonNull Uri uri, @Nullable ContentValues values, @Nullable String selection,
                    @Nullable String[] selectionArgs)
  {
    return 0;
  }
}
