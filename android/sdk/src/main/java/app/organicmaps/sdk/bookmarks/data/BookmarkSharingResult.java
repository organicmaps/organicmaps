package app.organicmaps.sdk.bookmarks.data;

import androidx.annotation.IntDef;
import androidx.annotation.Keep;
import androidx.annotation.NonNull;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;

// Called from JNI.
@Keep
public record BookmarkSharingResult(@Code int code, @NonNull String sharingPath, @NonNull String mimeType,
                                    @NonNull String errorString)
{
  @Retention(RetentionPolicy.SOURCE)
  @IntDef({SUCCESS, EMPTY_CATEGORY, ARCHIVE_ERROR, FILE_ERROR})
  public @interface Code
  {}

  public static final int SUCCESS = 0;
  public static final int EMPTY_CATEGORY = 1;
  public static final int ARCHIVE_ERROR = 2;
  public static final int FILE_ERROR = 3;
}
