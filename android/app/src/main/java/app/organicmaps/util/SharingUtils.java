package app.organicmaps.util;

import android.app.Activity;
import android.content.ClipData;
import android.content.ComponentName;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.location.Location;
import android.net.Uri;
import android.os.Build;
import android.util.Pair;
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContract;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.content.FileProvider;
import androidx.fragment.app.Fragment;
import app.organicmaps.BuildConfig;
import app.organicmaps.R;
import app.organicmaps.SplashActivity;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.bookmarks.data.BookmarkInfo;
import app.organicmaps.sdk.util.StorageUtils;
import app.organicmaps.sdk.util.log.Logger;
import java.io.File;
import java.io.IOException;

public class SharingUtils
{
  private static final String TAG = SharingUtils.class.getSimpleName();
  private static final String TEXT_MIME_TYPE = "text/plain";
  public static class ShareInfo
  {
    public String mMimeType = "";
    public String mSubject = "";
    public String mText = "";
    public String mMail = "";
    public String mFileName = "";
  }

  public record SharingIntent(@NonNull Intent intent, @Nullable Uri source)
  {
  }

  public static class SharingContract extends ActivityResultContract<SharingIntent, Pair<Uri, Uri>>
  {
    static private Uri sourceUri;

    @NonNull
    @Override
    public Intent createIntent(@NonNull Context context, SharingIntent input)
    {
      sourceUri = input.source();
      return input.intent();
    }

    @Override
    public Pair<Uri, Uri> parseResult(int resultCode, Intent intent)
    {
      if (resultCode == Activity.RESULT_OK && intent != null)
      {
        Uri dest = intent.getData();
        return new Pair<>(sourceUri, dest);
      }
      return null;
    }
  }

  // This utility class has only static methods
  private SharingUtils() {}

  public static void shareLocation(@NonNull Context context, @NonNull Location loc)
  {
    shareText(context, Framework.nativeGetShareDataForMyPosition(loc.getLatitude(), loc.getLongitude()));
  }

  public static void shareCurrentPlace(@NonNull Context context)
  {
    // The place page is open, so the core has the info (with metadata) to build the shared text.
    shareText(context, Framework.nativeGetShareData());
  }

  public static void shareBookmark(@NonNull Context context, @NonNull BookmarkInfo bookmark)
  {
    shareText(context, Framework.nativeGetShareDataForBookmark(bookmark.getBookmarkId()));
  }

  // Builds the email subject: place name or address, else a "current location" / generic fallback.
  // share_my_position is also read by the core, so it lives in the sdk module and needs its own R
  // (resource classes are non-transitive), while the subject formats are app-only.
  @NonNull
  private static String subjectFor(@NonNull Context context, @NonNull Framework.ShareData data)
  {
    if (data.mIsMyPosition)
      return context.getString(app.organicmaps.sdk.R.string.share_my_position);
    if (!data.mSubjectBasis.isEmpty())
      return context.getString(R.string.share_place_subject, data.mSubjectBasis);
    return context.getString(R.string.share_place_subject_default);
  }

  // Fires a text-share chooser. EXTRA_TEXT is used by messengers, EXTRA_HTML_TEXT and EXTRA_SUBJECT
  // by email apps (which is why the subject/HTML are safe to always attach).
  private static void shareText(@NonNull Context context, @NonNull Framework.ShareData data)
  {
    Intent intent = new Intent(Intent.ACTION_SEND);
    intent.setType(TEXT_MIME_TYPE);
    intent.putExtra(Intent.EXTRA_SUBJECT, subjectFor(context, data));
    intent.putExtra(Intent.EXTRA_TEXT, data.mText);
    intent.putExtra(Intent.EXTRA_HTML_TEXT, data.mHtml);
    context.startActivity(Intent.createChooser(intent, context.getString(R.string.share)));
  }

  private static void ProcessShareResult(@NonNull ContentResolver resolver, Pair<Uri, Uri> result)
  {
    if (resolver != null && result != null)
    {
      Uri sourceUri = result.first;
      Uri destinationUri = result.second;

      try
      {
        if (sourceUri != null && destinationUri != null)
          StorageUtils.copyFile(resolver, sourceUri, destinationUri);
      }
      catch (IOException e)
      {
        throw new RuntimeException(e);
      }
    }
  }
  public static ActivityResultLauncher<SharingIntent> RegisterLauncher(@NonNull Fragment fragment)
  {
    return fragment.registerForActivityResult(
        new SharingContract(), result -> ProcessShareResult(fragment.requireContext().getContentResolver(), result));
  }
  public static ActivityResultLauncher<SharingIntent> RegisterLauncher(@NonNull AppCompatActivity activity)
  {
    return activity.registerForActivityResult(new SharingContract(),
                                              result -> ProcessShareResult(activity.getContentResolver(), result));
  }

  public static void shareFile(Context context, ActivityResultLauncher<SharingIntent> launcher, ShareInfo info)
  {
    Intent intent = new Intent(Intent.ACTION_SEND);

    if (!info.mSubject.isEmpty())
      intent.putExtra(Intent.EXTRA_SUBJECT, info.mSubject);
    if (!info.mMail.isEmpty())
      intent.putExtra(Intent.EXTRA_EMAIL, new String[] {info.mMail});
    if (!info.mText.isEmpty())
      intent.putExtra(Intent.EXTRA_TEXT, info.mText);

    intent.setType(info.mMimeType);
    Uri fileUri = null;
    if (!info.mFileName.isEmpty())
    {
      fileUri = FileProvider.getUriForFile(context.getApplicationContext(), BuildConfig.FILE_PROVIDER_AUTHORITY,
                                           new File(info.mFileName));
      Logger.i(TAG, "Sharing file of type " + info.mMimeType);
      intent.putExtra(Intent.EXTRA_STREAM, fileUri);
      // createChooser copies the clip and read grant so the system can preview the attachment.
      intent.setClipData(ClipData.newRawUri(fileUri.getLastPathSegment(), fileUri));
      intent.setFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
    }

    final Intent chooser = Intent.createChooser(intent, context.getString(R.string.share));
    if (fileUri != null)
    {
      final Intent save = new Intent(Intent.ACTION_CREATE_DOCUMENT)
                              .setType(info.mMimeType)
                              .putExtra(Intent.EXTRA_TITLE, fileUri.getLastPathSegment());
      chooser.putExtra(Intent.EXTRA_INITIAL_INTENTS, new Intent[] {save});
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N)
        chooser.putExtra(Intent.EXTRA_EXCLUDE_COMPONENTS,
                         new ComponentName[] {new ComponentName(context, SplashActivity.class)});
    }
    launcher.launch(new SharingIntent(chooser, fileUri));
  }
}
