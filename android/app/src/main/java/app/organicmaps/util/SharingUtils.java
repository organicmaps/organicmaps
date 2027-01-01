package app.organicmaps.util;

import android.app.Activity;
import android.content.ClipData;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.location.Location;
import android.net.Uri;
import android.os.Build;
import android.util.Pair;
import android.widget.Toast;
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
import app.organicmaps.sdk.util.concurrency.ThreadPool;
import app.organicmaps.sdk.util.concurrency.UiThread;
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

    ShareInfo() {}

    ShareInfo(@NonNull String mimeType, String subject, String text, String mail, String fileName)
    {
      mMimeType = mimeType;
      mSubject = subject;
      mText = text;
      mMail = mail;
      mFileName = fileName;
    }
  }

  public static class SharingIntent
  {
    private final Intent mIntent;
    private Uri mSource;

    SharingIntent(@NonNull Intent intent, Uri source)
    {
      mIntent = intent;
      mSource = source;
    }

    SharingIntent(@NonNull Intent intent)
    {
      mIntent = intent;
    }

    public void SetSourceFile(@NonNull Uri source)
    {
      mSource = source;
    }

    Intent GetIntent()
    {
      return mIntent;
    }
    Uri GetSourceFile()
    {
      return mSource;
    }
  }

  public static class SharingContract extends ActivityResultContract<SharingIntent, Pair<Uri, Uri>>
  {
    static private Uri sourceUri;

    @NonNull
    @Override
    public Intent createIntent(@NonNull Context context, SharingIntent input)
    {
      sourceUri = input.GetSourceFile();
      return input.GetIntent();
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

  private static void processShareResult(@NonNull Context context, @Nullable Pair<Uri, Uri> result)
  {
    if (result == null || result.second == null)
      return;

    final Context app = context.getApplicationContext();
    ThreadPool.getStorage().execute(() -> {
      try
      {
        // Android can restore a document picker result after the process loses its source URI.
        if (result.first == null)
          throw new IOException("Missing source for the selected document");
        StorageUtils.copyFile(app.getContentResolver(), result.first, result.second);
      }
      catch (IOException | RuntimeException e)
      {
        Logger.w(TAG, "Failed to save shared file", e);
        UiThread.run(
            () -> Toast.makeText(app, R.string.bookmarks_error_message_share_general, Toast.LENGTH_LONG).show());
      }
    });
  }

  public static ActivityResultLauncher<SharingIntent> RegisterLauncher(@NonNull Fragment fragment)
  {
    return fragment.registerForActivityResult(new SharingContract(),
                                              result -> processShareResult(fragment.requireContext(), result));
  }

  public static ActivityResultLauncher<SharingIntent> RegisterLauncher(@NonNull AppCompatActivity activity)
  {
    return activity.registerForActivityResult(new SharingContract(), result -> processShareResult(activity, result));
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

    Intent chooser = Intent.createChooser(intent, context.getString(R.string.share));
    SharingIntent sharingIntent = new SharingIntent(chooser);

    if (!info.mFileName.isEmpty())
    {
      final Uri fileUri = FileProvider.getUriForFile(context.getApplicationContext(),
                                                     BuildConfig.FILE_PROVIDER_AUTHORITY, new File(info.mFileName));
      Logger.i(TAG, "Sharing file " + info.mMimeType + " " + info.mFileName + " with URI " + fileUri);
      intent.putExtra(Intent.EXTRA_STREAM, fileUri);
      intent.setType(info.mMimeType);

      // ClipData must be set explicitly: Intent.createChooser() does NOT
      // copy EXTRA_STREAM into ClipData, so without this the chooser
      // cannot grant URI read permission to the target app. This also
      // ensures Google Drive reads the correct filename from FileProvider
      // instead of falling back to EXTRA_SUBJECT.
      final String fileName = fileUri.getPathSegments().get(fileUri.getPathSegments().size() - 1);
      intent.setClipData(ClipData.newRawUri(fileName, fileUri));
      intent.setFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);

      Intent saveIntent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
      saveIntent.setType(info.mMimeType);
      saveIntent.putExtra(Intent.EXTRA_TITLE, fileName);

      Intent[] extraIntents = {saveIntent};

      // Prevent sharing to ourselves (supported from API Level 24).
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N)
      {
        ComponentName[] excludeSelf = {new ComponentName(context, SplashActivity.class)};
        chooser.putExtra(Intent.EXTRA_EXCLUDE_COMPONENTS, excludeSelf);
      }

      chooser.putExtra(Intent.EXTRA_INITIAL_INTENTS, extraIntents);

      sharingIntent.SetSourceFile(fileUri);
    }
    else
    {
      intent.setType(info.mMimeType);
    }

    launcher.launch(sharingIntent);
  }

  public static void shareBookmarkFile(Context context, ActivityResultLauncher<SharingIntent> launcher, String fileName,
                                       String mimeType)
  {
    final String subject = context.getString(R.string.share_bookmarks_email_subject);
    final String text = context.getString(R.string.share_bookmarks_email_body);

    ShareInfo info = new ShareInfo(mimeType, subject, text, "", fileName);
    shareFile(context, launcher, info);
  }
}
