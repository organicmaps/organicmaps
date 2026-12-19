package app.organicmaps.sdk.bookmarks.data;

import java.text.Normalizer;
import java.util.LinkedHashSet;
import java.util.regex.Pattern;
import android.util.Xml;
import java.io.FileInputStream;
import java.util.ArrayDeque;
import java.util.Deque;
import java.util.Locale;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;
import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import androidx.annotation.ColorInt;
import androidx.annotation.Keep;
import androidx.annotation.MainThread;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.WorkerThread;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.util.StorageUtils;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.sdk.util.log.Logger;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

@MainThread
public enum BookmarkManager {
  INSTANCE;

  private static final String[] BOOKMARKS_EXTENSIONS = Framework.nativeGetBookmarksFilesExts();

  private static final String TAG = BookmarkManager.class.getSimpleName();

  @NonNull
  private final BookmarkCategoriesDataProvider mCategoriesCoreDataProvider = new CoreBookmarkCategoriesDataProvider();

  @NonNull
  private BookmarkCategoriesDataProvider mCurrentDataProvider = mCategoriesCoreDataProvider;

  private final BookmarkCategoriesCache mBookmarkCategoriesCache = new BookmarkCategoriesCache();

  private int mLoadingGeneration;

  @NonNull
  private final List<BookmarksLoadingListener> mListeners = new ArrayList<>();

  @NonNull
  private final List<BookmarksSortingListener> mSortingListeners = new ArrayList<>();

  @NonNull
  private final List<BookmarksSharingListener> mSharingListeners = new ArrayList<>();

  @Nullable
  private OnElevationCurrentPositionChangedListener mOnElevationCurrentPositionChangedListener;

  @Nullable
  private OnElevationActivePointChangedListener mOnElevationActivePointChangedListener;

  @Nullable
  public Bookmark addNewBookmark(double lat, double lon)
  {
    return nativeAddBookmarkToLastEditedCategory(lat, lon);
  }

  public void addLoadingListener(@NonNull BookmarksLoadingListener listener)
  {
    mListeners.add(listener);
  }

  public void removeLoadingListener(@NonNull BookmarksLoadingListener listener)
  {
    mListeners.remove(listener);
  }

  public void addSortingListener(@NonNull BookmarksSortingListener listener)
  {
    mSortingListeners.add(listener);
  }

  public void removeSortingListener(@NonNull BookmarksSortingListener listener)
  {
    mSortingListeners.remove(listener);
  }

  public void addSharingListener(@NonNull BookmarksSharingListener listener)
  {
    mSharingListeners.add(listener);
  }

  public void removeSharingListener(@NonNull BookmarksSharingListener listener)
  {
    mSharingListeners.remove(listener);
  }

  public void setElevationActivePointChangedListener(@Nullable OnElevationActivePointChangedListener listener)
  {
    if (listener != null)
      nativeSetElevationActiveChangedListener();
    else
      nativeRemoveElevationActiveChangedListener();

    mOnElevationActivePointChangedListener = listener;
  }

  // Called from JNI.
  @Keep
  @SuppressWarnings("unused")
  @MainThread
  public void onBookmarksChanged()
  {
    updateCache();
  }

  // Called from JNI.
  @Keep
  @SuppressWarnings("unused")
  @MainThread
  private void onBookmarksLoadingStarted()
  {
    for (BookmarksLoadingListener listener : mListeners)
      listener.onBookmarksLoadingStarted();
  }

  // Called from JNI.
  @Keep
  @SuppressWarnings("unused")
  @MainThread
  private void onBookmarksLoadingFinished()
  {
    ++mLoadingGeneration;
    updateCache();
    mCurrentDataProvider = new CacheBookmarkCategoriesDataProvider();
    for (BookmarksLoadingListener listener : mListeners)
      listener.onBookmarksLoadingFinished();
  }

  /**
   * Counts the loads of the bookmark files that have completed. A load rebuilds every category from its file and
   * hands out fresh ids, so a screen holding ids has to notice one even when it happened while the screen was
   * not registered as a listener - between {@code onViewCreated()} and {@code onStart()}, or while stopped.
   * Comparing a snapshot of this against the current value is the only way: the callback above reaches
   * registered listeners only.
   */
  public int getLoadingGeneration()
  {
    return mLoadingGeneration;
  }

  // Called from JNI.
  @Keep
  @SuppressWarnings("unused")
  @MainThread
  private void onBookmarksSortingCompleted(@NonNull SortedBlock[] sortedBlocks, long timestamp)
  {
    for (BookmarksSortingListener listener : mSortingListeners)
      listener.onBookmarksSortingCompleted(sortedBlocks, timestamp);
  }

  // Called from JNI.
  @Keep
  @SuppressWarnings("unused")
  @MainThread
  private void onBookmarksSortingCancelled(long timestamp)
  {
    for (BookmarksSortingListener listener : mSortingListeners)
      listener.onBookmarksSortingCancelled(timestamp);
  }

  // Called from JNI.
  @Keep
  @SuppressWarnings("unused")
  @MainThread
  private void onBookmarksFileLoaded(boolean success, @NonNull String fileName, boolean isTemporaryFile)
  {
    // Android could create temporary file with bookmarks in some cases (KML/KMZ file is a blob
    // in the intent, so we have to create a temporary file on the disk). Here we can delete it.
    if (isTemporaryFile)
    {
      File tmpFile = new File(fileName);
      tmpFile.delete();
    }

    if (success)
    {
      for (BookmarksLoadingListener listener : mListeners)
        listener.onBookmarksFileImportSuccessful();
    }
    else
    {
      for (BookmarksLoadingListener listener : mListeners)
        listener.onBookmarksFileImportFailed();
    }
  }

  // Called from JNI.
  @Keep
  @SuppressWarnings("unused")
  @MainThread
  private void onPreparedFileForSharing(BookmarkSharingResult result)
  {
    for (BookmarksSharingListener listener : mSharingListeners)
      listener.onPreparedFileForSharing(result);
  }

  // Called from JNI.
  @Keep
  @SuppressWarnings("unused")
  @MainThread
  private void onElevationCurrentPositionChanged(long trackId, double distance)
  {
    if (mOnElevationCurrentPositionChangedListener != null)
      mOnElevationCurrentPositionChangedListener.onCurrentPositionChanged(trackId, distance);
  }

  public void setElevationCurrentPositionChangedListener(@Nullable OnElevationCurrentPositionChangedListener listener)
  {
    if (listener != null)
      nativeSetElevationCurrentPositionChangedListener();
    else
      nativeRemoveElevationCurrentPositionChangedListener();

    mOnElevationCurrentPositionChangedListener = listener;
  }

  // Called from JNI.
  @Keep
  @SuppressWarnings("unused")
  @MainThread
  private void onElevationActivePointChanged(long trackId, double distance)
  {
    if (mOnElevationActivePointChangedListener != null)
      mOnElevationActivePointChangedListener.onElevationActivePointChanged(trackId, distance);
  }

  @Nullable
  public Bookmark updateBookmarkPlacePage(long bmkId)
  {
    return nativeUpdateBookmarkPlacePage(bmkId);
  }

  public void updateTrackPlacePage()
  {
    nativeUpdateTrackPlacePage();
  }

  @Nullable
  public BookmarkInfo getBookmarkInfo(long bmkId)
  {
    return nativeGetBookmarkInfo(bmkId);
  }

  @NonNull
  public Track getTrack(long trackId)
  {
    return nativeGetTrack(trackId, Track.class);
  }

  public static void loadBookmarks()
  {
    nativeLoadBookmarks();
  }

  public void deleteCategory(long catId)
  {
    nativeDeleteCategory(catId);
  }

    /**
     * Deletes every list together with its bookmarks and tracks. The app expects at least one list to exist, so an
     * empty one with the given name is created afterwards, unless the core has already done that.
     */
    @MainThread
    public void deleteAllCategories(@NonNull String defaultCategoryName)
    {
        for (BookmarkCategory category : nativeGetBookmarkCategories())
            nativeDeleteCategory(category.getId());

        if (nativeGetBookmarkCategoriesCount() == 0)
            nativeCreateCategory(defaultCategoryName);
    }

  public void deleteTrack(long trackId)
  {
    nativeDeleteTrack(trackId);
  }

  public void deleteBookmark(long bmkId)
  {
    nativeDeleteBookmark(bmkId);
  }

  /**
   * Unlike {@link #getTrack(long)}, it does not assert on an already deleted track.
   */
  public boolean hasTrack(long trackId)
  {
    return nativeHasTrack(trackId);
  }

  /**
   * @return null if the area is already deleted.
   */
  @Nullable
  public AreaInfo getAreaInfo(long areaId)
  {
    return nativeGetAreaInfo(areaId);
  }

  public void deleteArea(long areaId)
  {
    nativeDeleteArea(areaId);
  }

  public void setAreaVisibility(long areaId, boolean visible)
  {
    nativeSetAreaVisibility(areaId, visible);
  }

  /**
   * A null name or description is kept as is. A non-null one replaces the text in every language.
   */
  public void setAreaParams(long areaId, @Nullable String name, @Nullable String description, @ColorInt int color)
  {
    nativeSetAreaParams(areaId, name, description, color);
  }

  /**
   * Deletes several bookmarks, tracks and areas at once. Ids that no longer exist are skipped.
   */
  public void deleteBookmarksAndTracks(@NonNull long[] bookmarkIds, @NonNull long[] trackIds, @NonNull long[] areaIds)
  {
    nativeDeleteBookmarksAndTracks(bookmarkIds, trackIds, areaIds);
  }

  /**
   * Moves several bookmarks, tracks and areas into {@code newCategoryId} at once. Ids that no longer exist and items
   * that already belong to the destination category are skipped.
   */
  public void moveBookmarksAndTracks(@NonNull long[] bookmarkIds, @NonNull long[] trackIds, @NonNull long[] areaIds,
                                     long newCategoryId)
  {
    nativeMoveBookmarksAndTracks(bookmarkIds, trackIds, areaIds, newCategoryId);
  }

  /**
   * Applies a custom color to several bookmarks, tracks and areas at once. Ids that no longer exist are skipped.
   * Areas keep the opacities of their fill and outline.
   */
  public void changeBookmarksAndTracksColor(@NonNull long[] bookmarkIds, @NonNull long[] trackIds,
                                            @NonNull long[] areaIds, @ColorInt int color)
  {
    nativeChangeBookmarksAndTracksColor(bookmarkIds, trackIds, areaIds, color);
  }

  public long createCategory(@NonNull String name)
  {
    return nativeCreateCategory(name);
  }

  public void showBookmarkOnMap(long bmkId)
  {
    nativeShowBookmarkOnMap(bmkId);
  }

  public void showBookmarkCategoryOnMap(long catId)
  {
    nativeShowBookmarkCategoryOnMap(catId);
  }

  @ColorInt
  public int getLastEditedColor()
  {
    return nativeGetLastEditedColor();
  }

  @MainThread
  public void loadBookmarksFile(@NonNull String path, boolean isTemporaryFile)
  {
    Logger.d(TAG, "Loading bookmarks file from: " + path);
    nativeLoadBookmarksFile(path, isTemporaryFile);
  }

  @WorkerThread
  static @Nullable String getBookmarksFilenameFromUri(@NonNull ContentResolver resolver, @NonNull Uri uri)
  {
    String filename = null;
    final String scheme = uri.getScheme();
    if ("content".equals(scheme))
    {
      try (Cursor cursor = resolver.query(uri, null, null, null, null))
      {
        if (cursor != null && cursor.moveToFirst())
        {
          final int columnIndex = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
          if (columnIndex >= 0)
            filename = cursor.getString(columnIndex);
        }
      }
    }

    if (filename == null)
    {
      filename = uri.getPath();
      if (filename == null)
        return null;
      final int cut = filename.lastIndexOf('/');
      if (cut != -1)
        filename = filename.substring(cut + 1);
    }
    // See IsBadCharForPath()
    filename = filename.replaceAll("[:/\\\\<>\"|?*]", "");

    final String lowerCaseFilename = filename.toLowerCase(java.util.Locale.ROOT);
    // Check that filename contains bookmarks extension.
    for (String ext : BOOKMARKS_EXTENSIONS)
    {
      if (lowerCaseFilename.endsWith(ext))
        return filename;
    }

    // Samsung browser adds .xml extension to downloaded gpx files.
    // Duplicate files have " (1).xml", " (2).xml" suffixes added.
    final String gpxExt = ".gpx";
    final int gpxStart = lowerCaseFilename.lastIndexOf(gpxExt);
    if (gpxStart != -1)
      return filename.substring(0, gpxStart + gpxExt.length());

    // Try get guess extension from the mime type.
    final String mime = resolver.getType(uri);
    if (mime != null)
    {
      final int i = mime.lastIndexOf('.');
      if (i != -1)
      {
        final String type = mime.substring(i + 1);
        if (type.equalsIgnoreCase("kmz"))
          return filename + ".kmz";
        else if (type.equalsIgnoreCase("kml+xml"))
          return filename + ".kml";
      }
      if (mime.endsWith("gpx+xml") || mime.endsWith("gpx")) // match application/gpx, application/gpx+xml
        return filename + ".gpx";
    }

    // Need to read file content and guess from its signature.
    final String extension = guessExtensionByContent(resolver, uri);
    if (extension != null)
      return filename + extension;

    // WhatsApp doesn't provide correct mime type and extension for GPX and GeoJson files.
    final String authority = uri.getAuthority();
    if (authority != null && authority.contains("com.whatsapp.provider.media"))
      return filename + ".gpx";

    return null;
  }

  @WorkerThread
  private static String guessExtensionByContent(@NonNull ContentResolver resolver, @NonNull Uri uri)
  {
    // If first symbol is '{' -> GeoJson
    // If first symbols 'PK' -> Zip archive, probably KMZ
    // If first symbol is '<' and contains '<kml'  -> KML
    // If first symbol is '<' and contains '<gpx'  -> GPX

    try (InputStream is = resolver.openInputStream(uri))
    {
      byte[] buf = new byte[512];
      int len = is.read(buf);
      if (len < 2)
        return null;

      // ZIP (first two bytes are 'PK')
      if (buf[0] == 0x50 && buf[1] == 0x4B)
        return ".kmz";

      // Skip UTF-8 BOM
      int i = (len >= 3 && buf[0] == (byte) 0xEF && buf[1] == (byte) 0xBB && buf[2] == (byte) 0xBF) ? 3 : 0;

      // Skip whitespace
      while (i < len && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\n' || buf[i] == '\r'))
        i++;
      if (i >= len)
        return null;

      // JSON
      if (buf[i] == '{' || buf[i] == '[')
        return ".geojson";

      // XML-based (KML, GPX)
      if (buf[i] == '<')
      {
        String s = new String(buf, i, len - i).toLowerCase();
        if (s.contains("<kml"))
          return ".kml";
        if (s.contains("<gpx"))
          return ".gpx";
      }

      return null;
    }
    catch (IOException e)
    {
      return null;
    }
  }

    public enum ImportResult
    {
        IMPORTED,
        SKIPPED,
        FAILED
    }

    @WorkerThread
    public boolean importBookmarksFile(@NonNull ContentResolver resolver, @NonNull Uri uri, @NonNull File tempDir)
    {
        return importBookmarksFile(resolver, uri, tempDir, null) == ImportResult.IMPORTED;
    }

    /**
     * @param knownListNames normalized names of lists that must not be imported again, or {@code null} to import
     *                       everything. The name of every imported file is added to the set, so duplicates within
     *                       one import run are skipped as well. Must only be touched from the calling thread.
     */
    @WorkerThread
    public ImportResult importBookmarksFile(@NonNull ContentResolver resolver, @NonNull Uri uri, @NonNull File tempDir,
                                            @Nullable Set<String> knownListNames)
    {
        Logger.i(TAG, "Importing bookmarks from " + uri);
        try
        {
            String filename = getBookmarksFilenameFromUri(resolver, uri);
            if (filename == null)
            {
                Logger.w(TAG, "Could not find a supported file type in " + uri);
                UiThread.run(() -> {
                    for (BookmarksLoadingListener listener : mListeners)
                        listener.onBookmarksFileUnsupported(uri);
                });
                return ImportResult.FAILED;
            }

            Logger.d(TAG, "Downloading bookmarks file from " + uri + " into " + filename);
            final File tempFile = new File(tempDir, filename);
            StorageUtils.copyFile(resolver, uri, tempFile);
            Logger.d(TAG, "Downloaded bookmarks file from " + uri + " into " + filename);

            if (knownListNames != null)
            {
                final Set<String> names = readListNameCandidates(tempFile, filename);
                boolean alreadyKnown = false;
                for (String name : names)
                {
                    if (knownListNames.contains(name))
                    {
                        alreadyKnown = true;
                        break;
                    }
                }
                Logger.i(TAG, (alreadyKnown ? "Skipping " : "Importing ") + filename + ", list name candidates: " + names);
                if (alreadyKnown)
                {
                    if (!tempFile.delete())
                        Logger.w(TAG, "Could not delete temporary file " + tempFile);
                    return ImportResult.SKIPPED;
                }
                knownListNames.addAll(names);
            }

            UiThread.run(() -> loadBookmarksFile(tempFile.getAbsolutePath(), true));
            return ImportResult.IMPORTED;
        }
        catch (IOException | SecurityException e)
        {
            Logger.e(TAG, "Could not download bookmarks file from " + uri, e);
            UiThread.run(() -> {
                for (BookmarksLoadingListener listener : mListeners)
                    listener.onBookmarksFileDownloadFailed(uri, e.toString());
            });
            return ImportResult.FAILED;
        }
    }

    private static final Pattern DOWNLOAD_SUFFIX = Pattern.compile("\\s*\\(\\d+\\)$");

    @NonNull
    public static String normalizeListName(@NonNull String name)
    {
        return Normalizer.normalize(name, Normalizer.Form.NFC).trim().replaceAll("\\s+", " ").toLowerCase(Locale.ROOT);
    }

    private static void addCandidate(@NonNull Set<String> names, @Nullable String name)
    {
        if (name != null && !name.trim().isEmpty())
            names.add(normalizeListName(name));
    }

    /** All names under which the list of this file could show up in the app, normalized. */
    @WorkerThread
    @NonNull
    private static Set<String> readListNameCandidates(@NonNull File file, @NonNull String filename)
    {
        final Set<String> names = new LinkedHashSet<>();
        final String lower = filename.toLowerCase(Locale.ROOT);
        try
        {
            if (lower.endsWith(".kml"))
            {
                try (InputStream is = new FileInputStream(file))
                {
                    addCandidate(names, readXmlName(is, "Document", true));
                }
            }
            else if (lower.endsWith(".kmz"))
            {
                try (ZipInputStream zis = new ZipInputStream(new FileInputStream(file)))
                {
                    ZipEntry entry;
                    while ((entry = zis.getNextEntry()) != null)
                    {
                        if (entry.getName().toLowerCase(Locale.ROOT).endsWith(".kml"))
                        {
                            addCandidate(names, readXmlName(zis, "Document", true));
                            break;
                        }
                    }
                }
            }
            else if (lower.endsWith(".gpx"))
            {
                for (String[] query : new String[][] {{"metadata", "true"}, {"trk", "false"}, {"rte", "false"}})
                {
                    try (InputStream is = new FileInputStream(file))
                    {
                        addCandidate(names, readXmlName(is, query[0], Boolean.parseBoolean(query[1])));
                    }
                }
            }
        }
        catch (IOException | XmlPullParserException e)
        {
            Logger.w(TAG, "Could not read list name from " + filename + ": " + e);
        }

        final int dot = filename.lastIndexOf('.');
        final String stem = dot > 0 ? filename.substring(0, dot) : filename;
        addCandidate(names, stem);
        addCandidate(names, DOWNLOAD_SUFFIX.matcher(stem).replaceFirst(""));
        return names;
    }

    /**
     * @param stopAtContent stop at the first point/track, because the list name always comes before them
     */
    @Nullable
    private static String readXmlName(@NonNull InputStream is, @NonNull String parentTag, boolean stopAtContent)
            throws XmlPullParserException, IOException
    {
        final XmlPullParser parser = Xml.newPullParser();
        parser.setInput(is, null);
        final Deque<String> stack = new ArrayDeque<>();
        for (int event = parser.getEventType(); event != XmlPullParser.END_DOCUMENT; event = parser.next())
        {
            if (event == XmlPullParser.START_TAG)
            {
                final String tag = parser.getName();
                if (stopAtContent && (tag.equals("Placemark") || tag.equals("wpt") || tag.equals("trk") || tag.equals("rte")))
                    return null;
                if (tag.equals("name") && parentTag.equals(stack.peek()))
                    return parser.nextText();
                stack.push(tag);
            }
            else if (event == XmlPullParser.END_TAG)
            {
                stack.pop();
            }
        }
        return null;
    }

  @WorkerThread
  public void importBookmarksFiles(@NonNull ContentResolver resolver, @NonNull List<Uri> uris, @NonNull File tempDir)
  {
    for (Uri uri : uris)
      importBookmarksFile(resolver, uri, tempDir);
  }

  public boolean isAsyncBookmarksLoadingInProgress()
  {
    return nativeIsAsyncBookmarksLoadingInProgress();
  }

  @NonNull
  public List<BookmarkCategory> getCategories()
  {
    return mCurrentDataProvider.getCategories();
  }
  public int getCategoriesCount()
  {
    return mCurrentDataProvider.getCategoriesCount();
  }

  @NonNull
  BookmarkCategoriesCache getBookmarkCategoriesCache()
  {
    return mBookmarkCategoriesCache;
  }

  private void updateCache()
  {
    getBookmarkCategoriesCache().update(mCategoriesCoreDataProvider.getCategories());
  }

  public void addCategoriesUpdatesListener(@NonNull DataChangedListener listener)
  {
    getBookmarkCategoriesCache().registerListener(listener);
  }

  public void removeCategoriesUpdatesListener(@NonNull DataChangedListener listener)
  {
    getBookmarkCategoriesCache().unregisterListener(listener);
  }

  @NonNull
  public BookmarkCategory getCategoryById(long categoryId)
  {
    return mCurrentDataProvider.getCategoryById(categoryId);
  }

  public boolean isUsedCategoryName(@NonNull String name)
  {
    return nativeIsUsedCategoryName(name);
  }

  public void prepareForSearch(long catId)
  {
    nativePrepareForSearch(catId);
  }

  public boolean areAllCategoriesVisible()
  {
    return nativeAreAllCategoriesVisible();
  }

  public boolean areAllCategoriesInvisible()
  {
    return nativeAreAllCategoriesInvisible();
  }

  public void setAllCategoriesVisibility(boolean visible)
  {
    nativeSetAllCategoriesVisibility(visible);
  }

  /// Sets individual track visibility. Uses EditSession internally for thread safety.
  /// Category visibility takes precedence: a track renders only if both category and track are visible.
  public void setTrackVisibility(long trackId, boolean visible)
  {
    nativeSetTrackVisibility(trackId, visible);
  }

  public void prepareCategoriesForSharing(long[] catIds, @NonNull FileType fileType)
  {
    nativePrepareFileForSharing(catIds, fileType.ordinal());
  }

  public void prepareTrackForSharing(long trackId, @NonNull FileType fileType)
  {
    nativePrepareTrackFileForSharing(trackId, fileType.ordinal());
  }

  public void setNotificationsEnabled(boolean enabled)
  {
    nativeSetNotificationsEnabled(enabled);
  }

  public void getSortedCategory(long catId, @BookmarkCategory.SortingType int sortingType, boolean hasMyPosition,
                                double lat, double lon, long timestamp)
  {
    nativeGetSortedCategory(catId, sortingType, hasMyPosition, lat, lon, timestamp);
  }

  @NonNull
  native BookmarkCategory nativeGetBookmarkCategory(long catId);

  @NonNull
  native BookmarkCategory[] nativeGetBookmarkCategories();

  native int nativeGetBookmarkCategoriesCount();

  public void setElevationActivePoint(long trackId, double distance)
  {
    nativeSetElevationActivePoint(trackId, distance);
  }

  @Nullable
  private native Bookmark nativeUpdateBookmarkPlacePage(long bmkId);

  private native void nativeUpdateTrackPlacePage();

  @Nullable
  private native BookmarkInfo nativeGetBookmarkInfo(long bmkId);

  @NonNull
  private native Track nativeGetTrack(long trackId, Class<Track> trackClazz);

  private static native void nativeLoadBookmarks();

  private native boolean nativeDeleteCategory(long catId);

  private native void nativeDeleteTrack(long trackId);

  private native void nativeDeleteBookmark(long bmkId);

  private static native boolean nativeHasTrack(long trackId);

  @Nullable
  private static native AreaInfo nativeGetAreaInfo(long areaId);

  private static native void nativeDeleteArea(long areaId);

  private static native void nativeSetAreaVisibility(long areaId, boolean visible);

  private static native void nativeSetAreaParams(long areaId, @Nullable String name, @Nullable String description,
                                                 @ColorInt int color);

  private static native void nativeDeleteBookmarksAndTracks(@NonNull long[] bookmarkIds, @NonNull long[] trackIds,
                                                            @NonNull long[] areaIds);

  private static native void nativeMoveBookmarksAndTracks(@NonNull long[] bookmarkIds, @NonNull long[] trackIds,
                                                          @NonNull long[] areaIds, long newCatId);

  private static native void nativeChangeBookmarksAndTracksColor(@NonNull long[] bookmarkIds, @NonNull long[] trackIds,
                                                                 @NonNull long[] areaIds, @ColorInt int color);

  /**
   * @return category Id
   */
  private native long nativeCreateCategory(@NonNull String name);

  private native void nativeShowBookmarkOnMap(long bmkId);

  private native void nativeShowBookmarkCategoryOnMap(long catId);

  @Nullable
  private native Bookmark nativeAddBookmarkToLastEditedCategory(double lat, double lon);

  @ColorInt
  private native int nativeGetLastEditedColor();

  private static native void nativeLoadBookmarksFile(@NonNull String path, boolean isTemporaryFile);

  private static native boolean nativeIsAsyncBookmarksLoadingInProgress();

  private static native boolean nativeIsUsedCategoryName(@NonNull String name);

  private static native void nativePrepareForSearch(long catId);

  private static native boolean nativeAreAllCategoriesVisible();

  private static native boolean nativeAreAllCategoriesInvisible();

  private static native void nativeSetAllCategoriesVisibility(boolean visible);

  private static native void nativeSetTrackVisibility(long trackId, boolean visible);

  private static native void nativePrepareFileForSharing(long[] catIds, int fileType);

  private static native void nativePrepareTrackFileForSharing(long trackId, int fileType);

  private static native void nativeSetNotificationsEnabled(boolean enabled);

  private native void nativeGetSortedCategory(long catId, @BookmarkCategory.SortingType int sortingType,
                                              boolean hasMyPosition, double lat, double lon, long timestamp);

  private static native void nativeSetElevationCurrentPositionChangedListener();

  public static native void nativeRemoveElevationCurrentPositionChangedListener();

  private static native void nativeSetElevationActivePoint(long trackId, double distanceInMeters);

  private static native void nativeSetElevationActiveChangedListener();

  public static native void nativeRemoveElevationActiveChangedListener();

  public interface BookmarksLoadingListener
  {
    default void onBookmarksLoadingStarted() {}
    default void onBookmarksLoadingFinished() {}
    default void onBookmarksFileUnsupported(@NonNull Uri uri) {}
    default void onBookmarksFileDownloadFailed(@NonNull Uri uri, @NonNull String string) {}
    default void onBookmarksFileImportSuccessful() {}
    default void onBookmarksFileImportFailed() {}
  }

  public interface BookmarksSortingListener
  {
    void onBookmarksSortingCompleted(@NonNull SortedBlock[] sortedBlocks, long timestamp);
    default void onBookmarksSortingCancelled(long timestamp){};
  }

  public interface BookmarksSharingListener
  {
    void onPreparedFileForSharing(@NonNull BookmarkSharingResult result);
  }

  public interface OnElevationActivePointChangedListener
  {
    void onElevationActivePointChanged(long trackId, double distance);
  }

  public interface OnElevationCurrentPositionChangedListener
  {
    void onCurrentPositionChanged(long trackId, double distance);
  }

  static class BookmarkCategoriesCache
  {
    @NonNull
    private final List<BookmarkCategory> mCategories = new ArrayList<>();
    @NonNull
    private final List<DataChangedListener> mListeners = new ArrayList<>();

    void update(@NonNull List<BookmarkCategory> categories)
    {
      mCategories.clear();
      mCategories.addAll(categories);
      notifyChanged();
    }

    @NonNull
    public List<BookmarkCategory> getCategories()
    {
      return Collections.unmodifiableList(mCategories);
    }

    public void registerListener(@NonNull DataChangedListener listener)
    {
      if (mListeners.contains(listener))
        throw new IllegalStateException("Observer " + listener + " is already registered.");

      mListeners.add(listener);
    }

    public void unregisterListener(@NonNull DataChangedListener listener)
    {
      int index = mListeners.indexOf(listener);
      if (index == -1)
        throw new IllegalStateException("Observer " + listener + " was not registered.");

      mListeners.remove(index);
    }

    protected void notifyChanged()
    {
      for (DataChangedListener item : mListeners)
        item.onChanged();
    }
  }
}
