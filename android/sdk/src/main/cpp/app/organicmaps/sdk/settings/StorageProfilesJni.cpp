#include "app/organicmaps/sdk/Framework.hpp"
#include "app/organicmaps/sdk/core/jni_helper.hpp"

#include "map/power_management/power_management_schemas.hpp"
#include "map/storage_profiles.hpp"
#include "map/storage_sync_engine.hpp"

#include "storage/storage.hpp"

#include "platform/platform.hpp"

#include <future>
#include <memory>
#include <mutex>
#include <string>

namespace
{
jclass g_storageProfilesManagerClass = nullptr;
jmethodID g_onLocalBookmarksChangedMethod = nullptr;
jmethodID g_onBookmarksStartupReadyMethod = nullptr;
jmethodID g_onAutoSyncCompletedMethod = nullptr;
jmethodID g_onAutoSyncProfileStartedMethod = nullptr;
std::once_flag g_callbacksInitFlag;

void EnsureManagerCallbacksInitialized(JNIEnv * env)
{
  if (g_storageProfilesManagerClass != nullptr)
    return;

  g_storageProfilesManagerClass = jni::GetGlobalClassRef(env, "app/organicmaps/settings/StorageProfilesManager");
  g_onLocalBookmarksChangedMethod =
      jni::GetStaticMethodID(env, g_storageProfilesManagerClass, "onNativeLocalBookmarksChanged", "()V");
  g_onBookmarksStartupReadyMethod =
      jni::GetStaticMethodID(env, g_storageProfilesManagerClass, "onNativeBookmarksStartupReady", "()V");
  g_onAutoSyncCompletedMethod =
      jni::GetStaticMethodID(env, g_storageProfilesManagerClass, "onNativeAutoSyncCompleted", "()V");
  g_onAutoSyncProfileStartedMethod = jni::GetStaticMethodID(env, g_storageProfilesManagerClass,
                                                            "onNativeAutoSyncProfileStarted", "(Ljava/lang/String;)V");
}

void NotifyJavaStaticVoidMethod(jmethodID methodId)
{
  JNIEnv * env = jni::GetEnv();
  if (env == nullptr || g_storageProfilesManagerClass == nullptr || methodId == nullptr)
    return;

  env->CallStaticVoidMethod(g_storageProfilesManagerClass, methodId);
  jni::HandleJavaException(env);
}

void NotifyJavaProfileSyncStarted(std::string const & profileName)
{
  JNIEnv * env = jni::GetEnv();
  if (env == nullptr || g_storageProfilesManagerClass == nullptr || g_onAutoSyncProfileStartedMethod == nullptr)
    return;

  jni::TScopedLocalRef jName(env, jni::ToJavaString(env, profileName));
  env->CallStaticVoidMethod(g_storageProfilesManagerClass, g_onAutoSyncProfileStartedMethod, jName.get());
  jni::HandleJavaException(env);
}

class AndroidJniSecretStorage : public storage_sync::ISecretStorage
{
public:
  bool SaveSecret(std::string const & key, std::string const & secret) override
  {
    JNIEnv * env = jni::GetEnv();
    static jclass const clazz = jni::GetGlobalClassRef(env, "app/organicmaps/settings/AndroidSecretStorage");
    static jmethodID const method =
        jni::GetStaticMethodID(env, clazz, "saveSecret", "(Ljava/lang/String;Ljava/lang/String;)Z");

    jni::TScopedLocalRef jKey(env, jni::ToJavaString(env, key));
    jni::TScopedLocalRef jSecret(env, jni::ToJavaString(env, secret));
    return env->CallStaticBooleanMethod(clazz, method, jKey.get(), jSecret.get()) == JNI_TRUE;
  }

  std::string LoadSecret(std::string const & key) const override
  {
    JNIEnv * env = jni::GetEnv();
    static jclass const clazz = jni::GetGlobalClassRef(env, "app/organicmaps/settings/AndroidSecretStorage");
    static jmethodID const method =
        jni::GetStaticMethodID(env, clazz, "loadSecret", "(Ljava/lang/String;)Ljava/lang/String;");

    jni::TScopedLocalRef jKey(env, jni::ToJavaString(env, key));
    jni::TScopedLocalRef jRes(env, static_cast<jstring>(env->CallStaticObjectMethod(clazz, method, jKey.get())));
    return jni::ToNativeString(env, static_cast<jstring>(jRes.get()));
  }

  void DeleteSecret(std::string const & key) override
  {
    JNIEnv * env = jni::GetEnv();
    static jclass const clazz = jni::GetGlobalClassRef(env, "app/organicmaps/settings/AndroidSecretStorage");
    static jmethodID const method = jni::GetStaticMethodID(env, clazz, "deleteSecret", "(Ljava/lang/String;)V");

    jni::TScopedLocalRef jKey(env, jni::ToJavaString(env, key));
    env->CallStaticVoidMethod(clazz, method, jKey.get());
  }
};

storage_sync::AutoSyncTrigger ParseTrigger(std::string const & triggerStr)
{
  if (triggerStr == "STARTUP")
    return storage_sync::AutoSyncTrigger::Startup;
  if (triggerStr == "PERIODIC")
    return storage_sync::AutoSyncTrigger::Periodic;
  return storage_sync::AutoSyncTrigger::LocalChange;
}

bool IsAutoSyncAllowedOnGuiThread()
{
  std::promise<bool> promise;
  auto future = promise.get_future();
  GetPlatform().RunTask(Platform::Thread::Gui, [&]()
  {
    auto * f = frm();
    bool const powerAllowed =
        f->GetPowerManager().IsFacilityEnabled(power_management::Facility::BookmarkCloudUploading);
    bool const hasMaps = f->GetStorage().GetDownloadedFilesCount() > 0;
    promise.set_value(powerAllowed && hasMaps);
  });
  return future.get();
}
}  // namespace

extern "C"
{
JNIEXPORT jstring JNICALL Java_app_organicmaps_settings_StorageProfilesManager_nativeInitAndLoad(JNIEnv * env, jclass)
{
  EnsureManagerCallbacksInitialized(env);

  auto & mgr = storage_sync::StorageProfilesManager::Instance();
  std::call_once(g_callbacksInitFlag, [&]()
  {
    mgr.SetSecretStorage(std::make_unique<AndroidJniSecretStorage>());
    mgr.Load();

    auto & bmManager = frm()->GetBookmarkManager();
    bmManager.SetStorageSyncCallbacks([]() { NotifyJavaStaticVoidMethod(g_onLocalBookmarksChangedMethod); },
                                      []() { NotifyJavaStaticVoidMethod(g_onBookmarksStartupReadyMethod); });

    if (bmManager.IsBookmarksLoaded())
      NotifyJavaStaticVoidMethod(g_onBookmarksStartupReadyMethod);
  });

  return jni::ToJavaString(env, mgr.SerializeAllToJson(true));
}

JNIEXPORT void JNICALL Java_app_organicmaps_settings_StorageProfilesManager_nativeSaveProfile(JNIEnv * env, jclass,
                                                                                              jstring profileJson)
{
  storage_sync::StorageProfilesManager::Instance().SaveProfileFromJson(jni::ToNativeString(env, profileJson));
}

JNIEXPORT void JNICALL Java_app_organicmaps_settings_StorageProfilesManager_nativeDeleteProfile(JNIEnv * env, jclass,
                                                                                                jstring profileId)
{
  storage_sync::StorageProfilesManager::Instance().DeleteProfile(jni::ToNativeString(env, profileId));
}

JNIEXPORT void JNICALL Java_app_organicmaps_settings_StorageProfilesManager_nativeSaveAll(JNIEnv * env, jclass,
                                                                                          jstring profilesJson)
{
  storage_sync::StorageProfilesManager::Instance().SaveAllFromJson(jni::ToNativeString(env, profilesJson));
}

JNIEXPORT jstring JNICALL Java_app_organicmaps_settings_StorageProfilesManager_nativeTestConnection(JNIEnv * env,
                                                                                                    jclass,
                                                                                                    jstring profileJson)
{
  std::string const resultJson =
      storage_sync::StorageProfilesManager::Instance().TestConnectionFromJson(jni::ToNativeString(env, profileJson));
  return jni::ToJavaString(env, resultJson);
}

JNIEXPORT jstring JNICALL Java_app_organicmaps_settings_StorageProfilesManager_nativeSyncProfile(
    JNIEnv * env, jclass, jstring profileId, jstring conflictResolution)
{
  std::string const resultJson = storage_sync::StorageProfilesManager::Instance().SyncProfileFromJson(
      frm()->GetBookmarkManager(), jni::ToNativeString(env, profileId), jni::ToNativeString(env, conflictResolution));
  return jni::ToJavaString(env, resultJson);
}

JNIEXPORT jboolean JNICALL Java_app_organicmaps_settings_StorageProfilesManager_nativeTryAutoSyncAll(JNIEnv * env,
                                                                                                     jclass,
                                                                                                     jstring triggerStr)
{
  EnsureManagerCallbacksInitialized(env);

  bool const isAutoSyncAllowed = IsAutoSyncAllowedOnGuiThread();
  auto const trigger = ParseTrigger(jni::ToNativeString(env, triggerStr));

  bool const anyUpdated = storage_sync::StorageSyncEngine::TryAutoSyncAll(
      frm()->GetBookmarkManager(), trigger, isAutoSyncAllowed,
      [](std::string const & profileName) { NotifyJavaProfileSyncStarted(profileName); });

  if (anyUpdated)
    NotifyJavaStaticVoidMethod(g_onAutoSyncCompletedMethod);

  return anyUpdated ? JNI_TRUE : JNI_FALSE;
}
}
