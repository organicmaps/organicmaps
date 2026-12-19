#include "app/organicmaps/sdk/Framework.hpp"
#include "app/organicmaps/sdk/bookmarks/data/Bookmark.hpp"
#include "app/organicmaps/sdk/bookmarks/data/BookmarkCategory.hpp"
#include "app/organicmaps/sdk/bookmarks/data/MapObject.hpp"
#include "app/organicmaps/sdk/core/jni_helper.hpp"
#include "app/organicmaps/sdk/util/Distance.hpp"

#include "kml/type_utils.hpp"

#include "map/bookmark_helpers.hpp"
#include "map/place_page_info.hpp"

#include "coding/zip_creator.hpp"

#include "geometry/mercator.hpp"

#include "platform/localization.hpp"
#include "platform/preferred_languages.hpp"

#include "base/macros.hpp"
#include "base/string_utils.hpp"

#include <functional>
#include <limits>
#include <optional>
#include <utility>

namespace
{
jclass g_bookmarkManagerClass;
jfieldID g_bookmarkManagerInstanceField;
jmethodID g_onBookmarksChangedMethod;
jmethodID g_onBookmarksLoadingStartedMethod;
jmethodID g_onBookmarksLoadingFinishedMethod;
jmethodID g_onBookmarksFileLoadedMethod;
jmethodID g_onPreparedFileForSharingMethod;
jmethodID g_onElevationActivePointChangedMethod;
jmethodID g_onElevationCurrentPositionChangedMethod;

jclass g_sortedBlockClass;
jmethodID g_sortedBlockConstructor;
jclass g_longClass;
jmethodID g_longConstructor;
jmethodID g_onBookmarksSortingCompleted;
jmethodID g_onBookmarksSortingCancelled;
jmethodID g_bookmarkInfoConstructor;
jclass g_bookmarkInfoClass;
jmethodID g_areaInfoConstructor;
jclass g_areaInfoClass;

void PrepareClassRefs(JNIEnv * env)
{
  if (g_bookmarkManagerClass)
    return;

  g_bookmarkManagerClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/bookmarks/data/BookmarkManager");
  g_bookmarkManagerInstanceField = jni::GetStaticFieldID(env, g_bookmarkManagerClass, "INSTANCE",
                                                         "Lapp/organicmaps/sdk/bookmarks/data/BookmarkManager;");

  jobject bookmarkManagerInstance = env->GetStaticObjectField(g_bookmarkManagerClass, g_bookmarkManagerInstanceField);
  g_onBookmarksChangedMethod = jni::GetMethodID(env, bookmarkManagerInstance, "onBookmarksChanged", "()V");
  g_onBookmarksLoadingStartedMethod =
      jni::GetMethodID(env, bookmarkManagerInstance, "onBookmarksLoadingStarted", "()V");
  g_onBookmarksLoadingFinishedMethod =
      jni::GetMethodID(env, bookmarkManagerInstance, "onBookmarksLoadingFinished", "()V");
  g_onBookmarksFileLoadedMethod =
      jni::GetMethodID(env, bookmarkManagerInstance, "onBookmarksFileLoaded", "(ZLjava/lang/String;Z)V");
  g_onPreparedFileForSharingMethod = jni::GetMethodID(env, bookmarkManagerInstance, "onPreparedFileForSharing",
                                                      "(Lapp/organicmaps/sdk/bookmarks/data/BookmarkSharingResult;)V");

  g_longClass = jni::GetGlobalClassRef(env, "java/lang/Long");
  g_longConstructor = jni::GetConstructorID(env, g_longClass, "(J)V");
  g_sortedBlockClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/bookmarks/data/SortedBlock");
  g_sortedBlockConstructor =
      jni::GetConstructorID(env, g_sortedBlockClass, "(Ljava/lang/String;[Ljava/lang/Long;[Ljava/lang/Long;)V");

  g_onBookmarksSortingCompleted = jni::GetMethodID(env, bookmarkManagerInstance, "onBookmarksSortingCompleted",
                                                   "([Lapp/organicmaps/sdk/bookmarks/data/SortedBlock;J)V");
  g_onBookmarksSortingCancelled = jni::GetMethodID(env, bookmarkManagerInstance, "onBookmarksSortingCancelled", "(J)V");
  g_bookmarkInfoClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/bookmarks/data/BookmarkInfo");
  g_bookmarkInfoConstructor = jni::GetConstructorID(env, g_bookmarkInfoClass,
                                                    "("
                                                    "J"                   // categoryId
                                                    "J"                   // bookmarkId
                                                    "Ljava/lang/String;"  // title
                                                    "Ljava/lang/String;"  // description
                                                    "Ljava/lang/String;"  // featureType
                                                    "I"                   // color
                                                    "I"                   // iconType
                                                    "Lapp/organicmaps/sdk/bookmarks/data/ParcelablePointD;"  // coords
                                                    "D"                                                      // scale
                                                    "Ljava/lang/String;"                                     // address
                                                    ")V");
  g_areaInfoClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/bookmarks/data/AreaInfo");
  g_areaInfoConstructor = jni::GetConstructorID(env, g_areaInfoClass,
                                                "("
                                                "J"                   // areaId
                                                "J"                   // categoryId
                                                "Ljava/lang/String;"  // name
                                                "Ljava/lang/String;"  // description
                                                "I"                   // color
                                                "Z"                   // isVisible
                                                ")V");

  g_onElevationCurrentPositionChangedMethod =
      jni::GetMethodID(env, bookmarkManagerInstance, "onElevationCurrentPositionChanged", "(JD)V");
  g_onElevationActivePointChangedMethod =
      jni::GetMethodID(env, bookmarkManagerInstance, "onElevationActivePointChanged", "(JD)V");
}

void OnElevationCurPositionChanged(JNIEnv * env, kml::TrackId trackId, double distance)
{
  ASSERT(g_bookmarkManagerClass, ());
  jobject bookmarkManagerInstance = env->GetStaticObjectField(g_bookmarkManagerClass, g_bookmarkManagerInstanceField);
  env->CallVoidMethod(bookmarkManagerInstance, g_onElevationCurrentPositionChangedMethod, static_cast<jlong>(trackId),
                      static_cast<jdouble>(distance));
  jni::HandleJavaException(env);
}

void OnElevationActivePointChanged(JNIEnv * env, kml::TrackId trackId, double distance)
{
  ASSERT(g_bookmarkManagerClass, ());
  jobject bookmarkManagerInstance = env->GetStaticObjectField(g_bookmarkManagerClass, g_bookmarkManagerInstanceField);
  env->CallVoidMethod(bookmarkManagerInstance, g_onElevationActivePointChangedMethod, static_cast<jlong>(trackId),
                      static_cast<jdouble>(distance));
  jni::HandleJavaException(env);
}

void OnBookmarksChanged(JNIEnv * env)
{
  ASSERT(g_bookmarkManagerClass, ());
  jobject bookmarkManagerInstance = env->GetStaticObjectField(g_bookmarkManagerClass, g_bookmarkManagerInstanceField);
  env->CallVoidMethod(bookmarkManagerInstance, g_onBookmarksChangedMethod);
  jni::HandleJavaException(env);
}

void OnAsyncLoadingStarted(JNIEnv * env)
{
  ASSERT(g_bookmarkManagerClass, ());
  jobject bookmarkManagerInstance = env->GetStaticObjectField(g_bookmarkManagerClass, g_bookmarkManagerInstanceField);
  env->CallVoidMethod(bookmarkManagerInstance, g_onBookmarksLoadingStartedMethod);
  jni::HandleJavaException(env);
}

void OnAsyncLoadingFinished(JNIEnv * env)
{
  ASSERT(g_bookmarkManagerClass, ());
  jobject bookmarkManagerInstance = env->GetStaticObjectField(g_bookmarkManagerClass, g_bookmarkManagerInstanceField);
  env->CallVoidMethod(bookmarkManagerInstance, g_onBookmarksLoadingFinishedMethod);
  jni::HandleJavaException(env);
}

void OnAsyncLoadingFileSuccess(JNIEnv * env, std::string const & fileName, bool isTemporaryFile)
{
  ASSERT(g_bookmarkManagerClass, ());
  jobject bookmarkManagerInstance = env->GetStaticObjectField(g_bookmarkManagerClass, g_bookmarkManagerInstanceField);
  jni::TScopedLocalRef jFileName(env, jni::ToJavaString(env, fileName));
  env->CallVoidMethod(bookmarkManagerInstance, g_onBookmarksFileLoadedMethod, true /* success */, jFileName.get(),
                      isTemporaryFile);
  jni::HandleJavaException(env);
}

void OnAsyncLoadingFileError(JNIEnv * env, std::string const & fileName, bool isTemporaryFile)
{
  ASSERT(g_bookmarkManagerClass, ());
  jobject bookmarkManagerInstance = env->GetStaticObjectField(g_bookmarkManagerClass, g_bookmarkManagerInstanceField);
  jni::TScopedLocalRef jFileName(env, jni::ToJavaString(env, fileName));
  env->CallVoidMethod(bookmarkManagerInstance, g_onBookmarksFileLoadedMethod, false /* success */, jFileName.get(),
                      isTemporaryFile);
  jni::HandleJavaException(env);
}

void OnPreparedFileForSharing(JNIEnv * env, BookmarkManager::SharingResult const & result)
{
  static jclass const classBookmarkSharingResult =
      jni::GetGlobalClassRef(env, "app/organicmaps/sdk/bookmarks/data/BookmarkSharingResult");
  // BookmarkSharingResult(long[] categoriesIds, @Code int code, @NonNull String sharingPath, @NonNull String mimeType,
  // @NonNull String errorString)
  static jmethodID const ctorBookmarkSharingResult = jni::GetConstructorID(
      env, classBookmarkSharingResult, "([JILjava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");

  jni::TScopedLocalLongArrayRef const categoriesIds(env, jni::ToJavaLongArray(env, result.m_categoriesIds));
  jni::TScopedLocalRef const sharingPath(env, jni::ToJavaString(env, result.m_sharingPath));
  jni::TScopedLocalRef const mimeType(env, jni::ToJavaString(env, result.m_mimeType));
  jni::TScopedLocalRef const errorString(env, jni::ToJavaString(env, result.m_errorString));

  jni::TScopedLocalRef const sharingResult(
      env, env->NewObject(classBookmarkSharingResult, ctorBookmarkSharingResult, categoriesIds.get(),
                          static_cast<jint>(result.m_code), sharingPath.get(), mimeType.get(), errorString.get()));

  ASSERT(g_bookmarkManagerClass, ());
  jobject bookmarkManagerInstance = env->GetStaticObjectField(g_bookmarkManagerClass, g_bookmarkManagerInstanceField);
  env->CallVoidMethod(bookmarkManagerInstance, g_onPreparedFileForSharingMethod, sharingResult.get());
  jni::HandleJavaException(env);
}

void OnCategorySortingResults(JNIEnv * env, long long timestamp,
                              BookmarkManager::SortedBlocksCollection && sortedBlocks,
                              BookmarkManager::SortParams::Status status)
{
  ASSERT(g_bookmarkManagerClass, ());
  ASSERT(g_sortedBlockClass, ());
  ASSERT(g_sortedBlockConstructor, ());

  jobject bookmarkManagerInstance = env->GetStaticObjectField(g_bookmarkManagerClass, g_bookmarkManagerInstanceField);

  if (status == BookmarkManager::SortParams::Status::Cancelled)
  {
    env->CallVoidMethod(bookmarkManagerInstance, g_onBookmarksSortingCancelled, static_cast<jlong>(timestamp));
    jni::HandleJavaException(env);
    return;
  }

  jni::TScopedLocalObjectArrayRef blocksRef(
      env, jni::ToJavaArray(env, g_sortedBlockClass, sortedBlocks,
                            [](JNIEnv * env, BookmarkManager::SortedBlock const & block)
  {
    jni::TScopedLocalRef blockNameRef(env, jni::ToJavaString(env, block.m_blockName));

    jni::TScopedLocalObjectArrayRef marksRef(
        env, jni::ToJavaArray(env, g_longClass, block.m_markIds, [](JNIEnv * env, kml::MarkId const & markId)
    { return env->NewObject(g_longClass, g_longConstructor, static_cast<jlong>(markId)); }));

    jni::TScopedLocalObjectArrayRef tracksRef(
        env, jni::ToJavaArray(env, g_longClass, block.m_trackIds, [](JNIEnv * env, kml::TrackId const & trackId)
    { return env->NewObject(g_longClass, g_longConstructor, static_cast<jlong>(trackId)); }));

    return env->NewObject(g_sortedBlockClass, g_sortedBlockConstructor, blockNameRef.get(), marksRef.get(),
                          tracksRef.get());
  }));
  env->CallVoidMethod(bookmarkManagerInstance, g_onBookmarksSortingCompleted, blocksRef.get(),
                      static_cast<jlong>(timestamp));
  jni::HandleJavaException(env);
}

}  // namespace

extern "C"
{
JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeShowBookmarkOnMap(JNIEnv *, jobject,
                                                                                               jlong bmkId)
{
  frm()->ShowBookmark(static_cast<kml::MarkId>(bmkId));
}

JNIEXPORT void JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeShowBookmarkCategoryOnMap(JNIEnv *, jobject, jlong catId)
{
  frm()->ShowBookmarkCategory(static_cast<kml::MarkGroupId>(catId), true /* animated */);
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeLoadBookmarks(JNIEnv * env, jclass)
{
  using namespace std::placeholders;

  PrepareClassRefs(env);
  BookmarkManager::AsyncLoadingCallbacks callbacks;
  callbacks.m_onStarted = std::bind(&OnAsyncLoadingStarted, env);
  callbacks.m_onFinished = std::bind(&OnAsyncLoadingFinished, env);
  callbacks.m_onFileSuccess = std::bind(&OnAsyncLoadingFileSuccess, env, _1, _2);
  callbacks.m_onFileError = std::bind(&OnAsyncLoadingFileError, env, _1, _2);
  frm()->GetBookmarkManager().SetAsyncLoadingCallbacks(std::move(callbacks));

  frm()->GetBookmarkManager().SetBookmarksChangedCallback(std::bind(&OnBookmarksChanged, env));

  frm()->LoadBookmarks();
}

JNIEXPORT jlong Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeCreateCategory(JNIEnv * env, jobject,
                                                                                             jstring name)
{
  auto const categoryId = frm()->GetBookmarkManager().CreateBookmarkCategory(jni::ToNativeString(env, name));
  frm()->GetBookmarkManager().SetLastEditedBmCategory(categoryId);
  return static_cast<jlong>(categoryId);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeDeleteCategory(JNIEnv *, jobject,
                                                                                                jlong catId)
{
  auto const categoryId = static_cast<kml::MarkGroupId>(catId);
  // `permanently` should be set to false when the Recently Deleted Lists feature be implemented
  return static_cast<jboolean>(
      frm()->GetBookmarkManager().GetEditSession().DeleteBmCategory(categoryId, true /* permanently */));
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeDeleteBookmark(JNIEnv *, jobject,
                                                                                            jlong bmkId)
{
  frm()->GetBookmarkManager().GetEditSession().DeleteBookmark(static_cast<kml::MarkId>(bmkId));
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeDeleteTrack(JNIEnv *, jobject, jlong trkId)
{
  // Routed through Framework so a Place Page showing this track is closed before deletion.
  frm()->DeleteTrack(static_cast<kml::TrackId>(trkId));
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeHasTrack(JNIEnv *, jclass,
                                                                                          jlong trackId)
{
  return static_cast<jboolean>(frm()->GetBookmarkManager().HasTrack(static_cast<kml::TrackId>(trackId)));
}

JNIEXPORT jobject Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeGetAreaInfo(JNIEnv * env, jclass,
                                                                                            jlong areaId)
{
  auto const & bm = frm()->GetBookmarkManager();
  auto const id = static_cast<kml::AreaId>(areaId);
  auto const * area = bm.GetArea(id);
  if (area == nullptr)
    return nullptr;
  jni::TScopedLocalRef const name(env, jni::ToJavaString(env, GetPreferredBookmarkStr(area->m_name)));
  jni::TScopedLocalRef const description(env, jni::ToJavaString(env, GetPreferredBookmarkStr(area->m_description)));
  return env->NewObject(g_areaInfoClass, g_areaInfoConstructor, areaId, static_cast<jlong>(bm.GetAreaGroupId(id)),
                        name.get(), description.get(), static_cast<jint>(GetAreaColor(area->m_style).GetARGB()),
                        static_cast<jboolean>(area->m_visible));
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeDeleteArea(JNIEnv *, jclass, jlong areaId)
{
  frm()->GetBookmarkManager().GetEditSession().DeleteArea(static_cast<kml::AreaId>(areaId));
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeSetAreaVisibility(JNIEnv *, jclass,
                                                                                               jlong areaId,
                                                                                               jboolean visible)
{
  frm()->GetBookmarkManager().GetEditSession().SetAreaVisibility(static_cast<kml::AreaId>(areaId),
                                                                 static_cast<bool>(visible));
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeSetAreaParams(JNIEnv * env, jclass,
                                                                                           jlong areaId, jstring name,
                                                                                           jstring description,
                                                                                           jint color)
{
  auto const toOptional = [env](jstring str) -> std::optional<std::string>
  {
    if (str == nullptr)
      return {};
    return jni::ToNativeString(env, str);
  };
  frm()->GetBookmarkManager().GetEditSession().SetAreaParams(static_cast<kml::AreaId>(areaId), toOptional(name),
                                                             toOptional(description),
                                                             dp::Color::FromARGB(static_cast<uint32_t>(color)));
}

// The batch operations themselves live in the core, where any platform can reach them: see
// BookmarkManager::EditSession and Framework::DeleteBookmarksAndTracks.
JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeDeleteBookmarksAndTracks(
    JNIEnv * env, jclass, jlongArray jBookmarkIds, jlongArray jTrackIds, jlongArray jAreaIds)
{
  frm()->DeleteBookmarksAndTracks(jni::ToNativeLongVector<kml::MarkIdCollection>(env, jBookmarkIds),
                                  jni::ToNativeLongVector<kml::TrackIdCollection>(env, jTrackIds),
                                  jni::ToNativeLongVector<kml::AreaIdCollection>(env, jAreaIds));
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeMoveBookmarksAndTracks(
    JNIEnv * env, jclass, jlongArray jBookmarkIds, jlongArray jTrackIds, jlongArray jAreaIds, jlong newCatId)
{
  frm()->GetBookmarkManager().GetEditSession().MoveBookmarksAndTracks(
      jni::ToNativeLongVector<kml::MarkIdCollection>(env, jBookmarkIds),
      jni::ToNativeLongVector<kml::TrackIdCollection>(env, jTrackIds),
      jni::ToNativeLongVector<kml::AreaIdCollection>(env, jAreaIds), static_cast<kml::MarkGroupId>(newCatId));
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeChangeBookmarksAndTracksColor(
    JNIEnv * env, jclass, jlongArray jBookmarkIds, jlongArray jTrackIds, jlongArray jAreaIds, jint color)
{
  frm()->GetBookmarkManager().GetEditSession().SetBookmarksAndTracksColor(
      jni::ToNativeLongVector<kml::MarkIdCollection>(env, jBookmarkIds),
      jni::ToNativeLongVector<kml::TrackIdCollection>(env, jTrackIds),
      jni::ToNativeLongVector<kml::AreaIdCollection>(env, jAreaIds), dp::Color::FromARGB(static_cast<uint32_t>(color)));
}

JNIEXPORT jobject Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeAddBookmarkToLastEditedCategory(
    JNIEnv * env, jobject, double lat, double lon)
{
  if (!frm()->HasPlacePageInfo())
    return nullptr;

  BookmarkManager & bmMng = frm()->GetBookmarkManager();

  place_page::Info const & info = g_framework->GetPlacePageInfo();

  auto bmData = info.MakeBookmarkData();
  bmData.m_point = mercator::FromLatLon(lat, lon);
  auto const lastEditedCategory = frm()->LastEditedBMCategory();
  bmData.m_color = frm()->LastEditedBMColor();

  auto const * createdBookmark = bmMng.GetEditSession().CreateBookmark(std::move(bmData), lastEditedCategory);

  auto buildInfo = info.GetBuildInfo();
  buildInfo.m_match = place_page::BuildInfo::Match::Everything;
  buildInfo.m_userMarkId = createdBookmark->GetId();
  frm()->UpdatePlacePageInfoForCurrentSelection(buildInfo);

  return CreateMapObject(env, g_framework->GetPlacePageInfo());
}

JNIEXPORT jlong Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeGetLastEditedCategory(JNIEnv *, jobject)
{
  return static_cast<jlong>(frm()->LastEditedBMCategory());
}

JNIEXPORT jint Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeGetLastEditedColor(JNIEnv *, jobject)
{
  return static_cast<jint>(kml::GetEffectiveColor(frm()->LastEditedBMColor()).GetARGB());
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeLoadBookmarksFile(JNIEnv * env, jclass,
                                                                                               jstring path,
                                                                                               jboolean isTemporaryFile)
{
  frm()->AddBookmarksFile(jni::ToNativeString(env, path), isTemporaryFile);
}

JNIEXPORT jboolean JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeIsAsyncBookmarksLoadingInProgress(JNIEnv *, jclass)
{
  return static_cast<jboolean>(frm()->GetBookmarkManager().IsAsyncLoadingInProgress());
}

JNIEXPORT jobject Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeUpdateBookmarkPlacePage(JNIEnv * env,
                                                                                                        jobject,
                                                                                                        jlong bmkId)
{
  if (!frm()->HasPlacePageInfo())
    return nullptr;

  auto & info = g_framework->GetPlacePageInfo();
  auto buildInfo = info.GetBuildInfo();
  buildInfo.m_userMarkId = static_cast<kml::MarkId>(bmkId);
  frm()->UpdatePlacePageInfoForCurrentSelection(buildInfo);

  return CreateMapObject(env, g_framework->GetPlacePageInfo());
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeUpdateTrackPlacePage(JNIEnv * env, jobject)
{
  if (!frm()->HasPlacePageInfo())
    return;

  frm()->UpdatePlacePageInfoForCurrentSelection();
}

JNIEXPORT jobject Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeGetBookmarkInfo(JNIEnv * env, jobject,
                                                                                                jlong bmkId)
{
  auto const bookmark = frm()->GetBookmarkManager().GetBookmark(static_cast<kml::MarkId>(bmkId));
  if (!bookmark)
    return nullptr;

  auto title = jni::ToJavaString(env, bookmark->GetPreferredName());
  auto description = jni::ToJavaString(env, bookmark->GetDescription());
  auto featureType = jni::ToJavaString(env, kml::GetLocalizedFeatureType(bookmark->GetData().m_featureTypes));
  auto color = static_cast<jint>(bookmark->GetColorForRendering().GetARGB());
  auto iconType = static_cast<jint>(bookmark->GetData().m_icon);
  auto coords = jni::GetNewParcelablePointD(env, bookmark->GetPivot());
  auto scale = static_cast<jdouble>(bookmark->GetScale());
  auto address = jni::ToJavaString(env, frm()->GetAddressAtPoint(bookmark->GetPivot()).FormatAddress());

  return env->NewObject(g_bookmarkInfoClass, g_bookmarkInfoConstructor, static_cast<jlong>(bookmark->GetGroupId()),
                        static_cast<jlong>(bmkId), title, description, featureType, color, iconType, coords, scale,
                        address);
}

JNIEXPORT jobject Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeGetTrack(JNIEnv * env, jobject,
                                                                                         jlong trackId,
                                                                                         jclass trackClazz)
{
  // Track(long trackId, long categoryId, boolean isRelationTrack, String name, String lengthString, int color,
  //       boolean isVisible)
  static jmethodID const cId =
      jni::GetConstructorID(env, trackClazz, "(JJZLjava/lang/String;Lapp/organicmaps/sdk/util/Distance;IZ)V");
  auto const kmlTrackId = static_cast<kml::TrackId>(trackId);
  auto const * nTrack = frm()->GetBookmarkManager().GetTrack(kmlTrackId);

  ASSERT(nTrack, ("Track must not be null with id:)", trackId));

  auto const isRelationTrack = static_cast<jboolean>(kmlTrackId == kml::kTempRelationTrackId);
  auto const categoryId = isRelationTrack ? kml::kInvalidMarkGroupId : nTrack->GetGroupId();
  return env->NewObject(trackClazz, cId, trackId, static_cast<jlong>(categoryId), isRelationTrack,
                        jni::ToJavaString(env, nTrack->GetName()),
                        ToJavaDistance(env, platform::Distance::CreateFormatted(nTrack->GetLengthMeters())),
                        nTrack->GetColor(0).GetARGB(), static_cast<jboolean>(nTrack->IsVisible()));
}

JNIEXPORT jboolean JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeIsUsedCategoryName(JNIEnv * env, jclass, jstring name)
{
  return static_cast<jboolean>(frm()->GetBookmarkManager().IsUsedCategoryName(jni::ToNativeString(env, name)));
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativePrepareForSearch(JNIEnv *, jclass,
                                                                                              jlong catId)
{
  frm()->GetBookmarkManager().PrepareForSearch(static_cast<kml::MarkGroupId>(catId));
}

JNIEXPORT jboolean JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeAreAllCategoriesInvisible(JNIEnv *, jclass)
{
  return static_cast<jboolean>(frm()->GetBookmarkManager().AreAllCategoriesInvisible());
}

JNIEXPORT jboolean JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeAreAllCategoriesVisible(JNIEnv *, jclass)
{
  return static_cast<jboolean>(frm()->GetBookmarkManager().AreAllCategoriesVisible());
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeSetAllCategoriesVisibility(
    JNIEnv *, jclass, jboolean visible)
{
  frm()->GetBookmarkManager().SetAllCategoriesVisibility(static_cast<bool>(visible));
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeSetTrackVisibility(JNIEnv *, jclass,
                                                                                                jlong trackId,
                                                                                                jboolean visible)
{
  frm()->SetTrackVisibility(static_cast<kml::TrackId>(trackId), static_cast<bool>(visible));
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativePrepareTrackFileForSharing(JNIEnv * env,
                                                                                                        jclass,
                                                                                                        jlong trackId,
                                                                                                        jint fileType)
{
  frm()->GetBookmarkManager().PrepareTrackFileForSharing(static_cast<kml::TrackId>(trackId),
                                                         [env](BookmarkManager::SharingResult const & result)
  { OnPreparedFileForSharing(env, result); }, static_cast<FileType>(fileType));
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativePrepareFileForSharing(JNIEnv * env, jclass,
                                                                                                   jlongArray catIds,
                                                                                                   jint fileType)
{
  auto catIdsVector = jni::ToNativeLongVector<kml::GroupIdCollection>(env, catIds);
  frm()->GetBookmarkManager().PrepareFileForSharing(std::move(catIdsVector),
                                                    [env](BookmarkManager::SharingResult const & result)
  { OnPreparedFileForSharing(env, result); }, static_cast<FileType>(fileType));
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeSetNotificationsEnabled(JNIEnv *, jclass,
                                                                                                     jboolean enabled)
{
  frm()->GetBookmarkManager().SetNotificationsEnabled(static_cast<bool>(enabled));
}

JNIEXPORT jboolean JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeAreNotificationsEnabled(JNIEnv *, jclass)
{
  return static_cast<jboolean>(frm()->GetBookmarkManager().AreNotificationsEnabled());
}

JNIEXPORT jobject JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeGetBookmarkCategory(JNIEnv * env, jobject, jlong id)
{
  return ToJavaBookmarkCategory(env, static_cast<kml::MarkGroupId>(id));
}

JNIEXPORT jobjectArray JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeGetBookmarkCategories(JNIEnv * env, jobject)
{
  auto const & bm = frm()->GetBookmarkManager();
  auto const & ids = bm.GetSortedBmGroupIdList();

  return ToJavaBookmarkCategories(env, ids);
}

JNIEXPORT jint JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeGetBookmarkCategoriesCount(JNIEnv * env, jobject)
{
  auto const & bm = frm()->GetBookmarkManager();
  auto const count = bm.GetBmGroupsCount();

  return static_cast<jint>(count);
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeGetSortedCategory(
    JNIEnv * env, jobject, jlong catId, jint sortingType, jboolean hasMyPosition, jdouble lat, jdouble lon,
    jlong timestamp)
{
  auto & bm = frm()->GetBookmarkManager();
  BookmarkManager::SortParams sortParams;
  sortParams.m_groupId = static_cast<kml::MarkGroupId>(catId);
  sortParams.m_sortingType = static_cast<BookmarkManager::SortingType>(sortingType);
  sortParams.m_hasMyPosition = static_cast<bool>(hasMyPosition);
  sortParams.m_myPosition = mercator::FromLatLon(static_cast<double>(lat), static_cast<double>(lon));
  sortParams.m_onResults =
      std::bind(&OnCategorySortingResults, env, timestamp, std::placeholders::_1, std::placeholders::_2);

  bm.GetSortedCategory(sortParams);
}

JNIEXPORT void JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeSetElevationCurrentPositionChangedListener(JNIEnv * env,
                                                                                                         jclass)
{
  frm()->GetBookmarkManager().SetElevationMyPositionChangedCallback([env](kml::TrackId trackId, double distance)
  { OnElevationCurPositionChanged(env, trackId, distance); });
}

JNIEXPORT void JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeRemoveElevationCurrentPositionChangedListener(JNIEnv *,
                                                                                                            jclass)
{
  frm()->GetBookmarkManager().SetElevationMyPositionChangedCallback(nullptr);
}

JNIEXPORT void Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeSetElevationActivePoint(
    JNIEnv *, jclass, jlong trackId, jdouble distanceInMeters)
{
  auto & bm = frm()->GetBookmarkManager();
  bm.SetElevationActivePoint(static_cast<kml::TrackId>(trackId), static_cast<double>(distanceInMeters));
}

JNIEXPORT void JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeSetElevationActiveChangedListener(JNIEnv * env, jclass)
{
  frm()->GetBookmarkManager().SetElevationActivePointChangedCallback([env](kml::TrackId trackId, double distance)
  { OnElevationActivePointChanged(env, trackId, distance); });
}

JNIEXPORT void JNICALL
Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeRemoveElevationActiveChangedListener(JNIEnv *, jclass)
{
  frm()->GetBookmarkManager().SetElevationActivePointChangedCallback(nullptr);
}

JNIEXPORT jlong JNICALL Java_app_organicmaps_sdk_bookmarks_data_BookmarkManager_nativeFindBookmarkAtPoint(
    JNIEnv * env, jobject, jdouble lat, jdouble lon, jstring jName, jstring jCategoryName)
{
  if (!g_framework)
    return -1;

  auto const & bm = frm()->GetBookmarkManager();
  auto const mercatorPoint = mercator::FromLatLon(static_cast<double>(lat), static_cast<double>(lon));
  double constexpr kSearchRadiusM = 2.0;
  auto const searchRect = mercator::RectByCenterXYAndSizeInMeters(mercatorPoint, kSearchRadiusM);

  std::string const name = jName != nullptr ? jni::ToNativeString(env, jName) : std::string();
  std::string const categoryName = jCategoryName != nullptr ? jni::ToNativeString(env, jCategoryName) : std::string();

  kml::MarkId bestId = kml::kInvalidMarkId;
  int bestPriority = -1;
  double bestDistSq = std::numeric_limits<double>::max();

  for (auto const groupId : bm.GetUnsortedBmGroupsIdList())
  {
    bool const categoryMatches = !categoryName.empty() && bm.GetCategoryName(groupId) == categoryName;

    for (auto const markId : bm.GetUserMarkIds(groupId))
    {
      auto const * bookmark = bm.GetBookmark(markId);
      if (bookmark == nullptr)
        continue;

      auto const & pivot = bookmark->GetPivot();
      if (!searchRect.IsPointInside(pivot))
        continue;

      bool const nameMatches = !name.empty() && bookmark->GetPreferredName() == name;
      // Prefer exact (name + category) > name > category > coordinate-only match within 2m.
      int const priority = (nameMatches ? 2 : 0) + (categoryMatches ? 1 : 0);
      double const distSq = mercatorPoint.SquaredLength(pivot);
      if (priority > bestPriority || (priority == bestPriority && distSq < bestDistSq))
      {
        bestPriority = priority;
        bestDistSq = distSq;
        bestId = markId;
      }
    }
  }

  return bestId != kml::kInvalidMarkId ? static_cast<jlong>(bestId) : -1;
}

JNIEXPORT jboolean JNICALL
Java_app_organicmaps_sdk_widget_placepage_PlacePageButtonFactory_nativeHasRecentlyDeletedBookmark(JNIEnv *, jclass)
{
  return frm()->GetBookmarkManager().HasRecentlyDeletedBookmark();
}
}  // extern "C"
