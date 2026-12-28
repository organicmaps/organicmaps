#include <jni.h>

#include "app/organicmaps/sdk/core/jni_helper.hpp"

#include "base/logging.hpp"

#include "editor/osm_auth.hpp"
#include "editor/server_api.hpp"

extern "C"
{
JNIEXPORT jstring Java_app_organicmaps_sdk_editor_OsmOAuth_nativeGetOAuth2Url(JNIEnv * env, jclass)
{
  auto const auth = osm::OsmOAuth::ServerAuth();
  return jni::ToJavaString(env, auth.BuildOAuth2Url());
}

// Do not log or forward exception text. It can contain redirects and full server responses.
JNIEXPORT jint Java_app_organicmaps_sdk_editor_OsmOAuth_nativeAuthWithPassword(JNIEnv * env, jclass, jstring login,
                                                                               jstring password, jobjectArray outToken)
{
  // Matches OsmOAuth.AUTH_*.
  enum Result
  {
    Success,
    InvalidCredentials,
    NetworkError,
    Failure
  };
  auto auth = osm::OsmOAuth::ServerAuth();
  try
  {
    if (!auth.AuthorizePassword(jni::ToNativeString(env, login), jni::ToNativeString(env, password)))
      return InvalidCredentials;
    if (auth.GetAuthToken().empty())
      return Failure;
    env->SetObjectArrayElement(outToken, 0, jni::ToJavaString(env, auth.GetAuthToken()));
    return Success;
  }
  catch (osm::OsmOAuth::NetworkError const &)
  {
    return NetworkError;
  }
  catch (std::exception const &)
  {
    LOG(LWARNING, ("OpenStreetMap password sign-in failed"));
    return Failure;
  }
}

JNIEXPORT jstring Java_app_organicmaps_sdk_editor_OsmOAuth_nativeAuthWithOAuth2Code(JNIEnv * env, jclass,
                                                                                    jstring oauth2code)
{
  auto auth = osm::OsmOAuth::ServerAuth();
  try
  {
    auto const token = auth.FinishAuthorization(jni::ToNativeString(env, oauth2code));
    if (!token.empty())
      return jni::ToJavaString(env, token);
  }
  catch (osm::OsmOAuth::OsmOAuthException const &)
  {
    LOG(LWARNING, ("OpenStreetMap sign-in failed"));
  }
  return nullptr;
}

JNIEXPORT jobject Java_app_organicmaps_sdk_editor_OsmOAuth_nativeGetOsmProfile(JNIEnv * env, jclass, jstring token)
{
  osm::UserPreferences prefs;
  try
  {
    auto const auth = osm::OsmOAuth::ServerAuth(jni::ToNativeString(env, token));
    prefs = osm::ServerApi06(auth).GetUserPreferences();
  }
  catch (std::exception const &)
  {
    // A parse error can include the user's full profile.
    LOG(LWARNING, ("Cannot load the OpenStreetMap profile"));
    return nullptr;
  }

  static auto const profileClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/editor/OsmOAuth$Profile");
  static auto const ctor = jni::GetConstructorID(env, profileClass, "(Ljava/lang/String;I)V");
  return env->NewObject(profileClass, ctor, jni::ToJavaStringWithSupplementalCharsFix(env, prefs.m_displayName),
                        static_cast<jint>(prefs.m_changesets));
}

JNIEXPORT jstring Java_app_organicmaps_sdk_editor_OsmOAuth_nativeGetHistoryUrl(JNIEnv * env, jclass, jstring user)
{
  return jni::ToJavaString(env, osm::OsmOAuth::ServerAuth().GetHistoryURL(jni::ToNativeString(env, user)));
}

JNIEXPORT jstring Java_app_organicmaps_sdk_editor_OsmOAuth_nativeGetNotesUrl(JNIEnv * env, jclass, jstring user)
{
  return jni::ToJavaString(env, osm::OsmOAuth::ServerAuth().GetNotesURL(jni::ToNativeString(env, user)));
}
}  // extern "C"
