#include "Framework.hpp"

#include "app/organicmaps/sdk/core/jni_helper.hpp"

#include "app/organicmaps/sdk/platform/AndroidPlatform.hpp"

#include "storage/storage_defines.hpp"

#include "geometry/mercator.hpp"

#include "base/logging.hpp"

#include "platform/settings.hpp"

namespace
{
void OnRenderingInitializationFinished(std::shared_ptr<jobject> const & listener)
{
  JNIEnv * env = jni::GetEnv();
  env->CallVoidMethod(*listener, jni::GetMethodID(env, *listener.get(), "onRenderingInitializationFinished", "()V"));
}
}  // namespace

extern "C"
{
JNIEXPORT jobject Java_app_organicmaps_sdk_Map_getAccessibilityScrollState(JNIEnv * env, jclass, jdouble lat,
                                                                           jdouble lon)
{
  if (!g_framework->IsDrapeEngineCreated())
    return nullptr;
  static jclass const stateClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/MapScrollState");
  static jmethodID const constructor = jni::GetConstructorID(env, stateClass, "(DDDD)V");
  auto const state = g_framework->NativeFramework()->GetAccessibleMapScrollState({lat, lon});
  return env->NewObject(stateClass, constructor, state.m_center.m_lat, state.m_center.m_lon, state.m_delta.x,
                        state.m_delta.y);
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Map_getAccessibilitySnapshot(JNIEnv * env, jclass)
{
  static jclass const objectClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/MapAccessibleObject");
  static jmethodID const objectConstructor =
      jni::GetConstructorID(env, objectClass, "(JILjava/lang/String;Ljava/lang/String;FFFFDDZ)V");
  static jclass const snapshotClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/MapAccessibilitySnapshot");
  static jmethodID const snapshotConstructor =
      jni::GetConstructorID(env, snapshotClass, "([Lapp/organicmaps/sdk/MapAccessibleObject;Ljava/lang/String;DDDZ)V");
  auto const snapshot = g_framework->NativeFramework()->GetAccessibleMapSnapshot();
  jni::TScopedLocalRef objects(env, jni::ToJavaArray(env, objectClass, snapshot.m_objects,
                                                     [](JNIEnv * env, ::Framework::AccessibleMapObject const & object)
  {
    jni::TScopedLocalRef title(env, jni::ToJavaString(env, object.m_title));
    jni::TScopedLocalRef category(env, jni::ToJavaString(env, object.m_category));
    auto const ll = mercator::ToLatLon(object.m_position);
    return env->NewObject(objectClass, objectConstructor, static_cast<jlong>(object.m_id), object.m_kind, title.get(),
                          category.get(), static_cast<jfloat>(object.m_bounds.minX()),
                          static_cast<jfloat>(object.m_bounds.minY()), static_cast<jfloat>(object.m_bounds.maxX()),
                          static_cast<jfloat>(object.m_bounds.maxY()), ll.m_lat, ll.m_lon,
                          static_cast<jboolean>(object.m_selected));
  }));
  jni::TScopedLocalRef ruler(env, jni::ToJavaString(env, snapshot.m_ruler));
  auto const reference = mercator::ToLatLon(snapshot.m_reference);
  return env->NewObject(snapshotClass, snapshotConstructor, objects.get(), ruler.get(), snapshot.m_bearing,
                        reference.m_lat, reference.m_lon, static_cast<jboolean>(snapshot.m_userReference));
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Map_selectAccessibleMapObject(JNIEnv *, jclass, jlong id)
{
  return g_framework->NativeFramework()->SelectAccessibleMapObject(static_cast<uint64_t>(id));
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Map_openAccessibleMapCenter(JNIEnv *, jclass)
{
  auto & framework = *g_framework->NativeFramework();
  place_page::BuildInfo info;
  info.m_source = place_page::BuildInfo::Source::User;
  info.m_mercator = framework.GetViewportCenter();
  info.m_match = place_page::BuildInfo::Match::Nothing;
  framework.BuildAndSetPlacePageInfo(info);
  return true;
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Map_resetAccessibleCompass(JNIEnv *, jclass)
{
  return g_framework->NativeFramework()->ResetAccessibleCompass();
}

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Map_getVisibleRoutePoints(JNIEnv * env, jclass)
{
  static jclass const clazz = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/MapRoutePoint");
  static jmethodID const constructor = jni::GetConstructorID(env, clazz, "(JLjava/lang/String;IIFFDD)V");
  auto const points = g_framework->NativeFramework()->GetVisibleRoutePoints();
  return jni::ToJavaArray(env, clazz, points, [](JNIEnv * env, ::Framework::VisibleRoutePoint const & point)
  {
    jni::TScopedLocalRef title(env, jni::ToJavaString(env, point.m_data.m_title));
    auto const ll = mercator::ToLatLon(point.m_data.m_position);
    return env->NewObject(clazz, constructor, static_cast<jlong>(point.m_id), title.get(),
                          static_cast<jint>(point.m_data.m_pointType),
                          static_cast<jint>(point.m_data.m_intermediateIndex), static_cast<jfloat>(point.m_pixel.x),
                          static_cast<jfloat>(point.m_pixel.y), ll.m_lat, ll.m_lon);
  });
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Map_selectRoutePoint(JNIEnv *, jclass, jlong id)
{
  return g_framework->NativeFramework()->SelectRoutePoint(static_cast<kml::MarkId>(id));
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Map_nativeCreateEngine(JNIEnv * env, jclass, jobject surface, jint density,
                                                                   jboolean firstLaunch, jboolean isLaunchByDeepLink,
                                                                   jint appVersionCode, jboolean isCustomROM)
{
  return g_framework->CreateDrapeEngine(env, surface, density, firstLaunch, isLaunchByDeepLink,
                                        base::asserted_cast<uint32_t>(appVersionCode), isCustomROM);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Map_nativeIsEngineCreated(JNIEnv *, jclass)
{
  return g_framework->IsDrapeEngineCreated();
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeUpdateEngineDpi(JNIEnv *, jclass, jint dpi)
{
  return g_framework->UpdateDpi(dpi);
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeExecuteMapApiRequest(JNIEnv * env, jclass)
{
  return g_framework->ExecuteMapApiRequest();
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeSetRenderingInitializationFinishedListener(JNIEnv *, jclass,
                                                                                             jobject listener)
{
  if (listener)
  {
    g_framework->NativeFramework()->SetGraphicsContextInitializationHandler(
        std::bind(&OnRenderingInitializationFinished, jni::make_global_ref(listener)));
  }
  else
  {
    g_framework->NativeFramework()->SetGraphicsContextInitializationHandler(nullptr);
  }
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Map_nativeAttachSurface(JNIEnv * env, jclass, jobject surface)
{
  return g_framework->AttachSurface(env, surface);
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeDetachSurface(JNIEnv *, jclass, jboolean destroySurface)
{
  g_framework->DetachSurface(destroySurface);
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeSurfaceChanged(JNIEnv * env, jclass, jobject surface, jint w, jint h)
{
  g_framework->Resize(env, surface, w, h);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Map_nativeDestroySurfaceOnDetach(JNIEnv *, jclass)
{
  return g_framework->DestroySurfaceOnDetach();
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativePauseSurfaceRendering(JNIEnv *, jclass)
{
  g_framework->PauseSurfaceRendering();
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeResumeSurfaceRendering(JNIEnv *, jclass)
{
  g_framework->ResumeSurfaceRendering();
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeUpdateMyPositionRoutingOffset(JNIEnv * env, jclass clazz, int offsetY)
{
  g_framework->UpdateMyPositionRoutingOffset(offsetY);
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeApplyWidgets(JNIEnv *, jclass)
{
  g_framework->ApplyWidgets();
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeCleanWidgets(JNIEnv *, jclass)
{
  g_framework->CleanWidgets();
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeSetupWidget(JNIEnv *, jclass, jint widget, jfloat x, jfloat y,
                                                              jint anchor)
{
  g_framework->SetupWidget(static_cast<gui::EWidget>(widget), x, y, static_cast<dp::Anchor>(anchor));
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeCompassUpdated(JNIEnv *, jclass, jdouble north, jboolean forceRedraw)
{
  location::CompassInfo info;
  info.m_bearing = north;

  g_framework->OnCompassUpdated(info, forceRedraw);
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeScalePlus(JNIEnv *, jclass)
{
  g_framework->Scale(::Framework::SCALE_MAG);
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeScaleMinus(JNIEnv *, jclass)
{
  g_framework->Scale(::Framework::SCALE_MIN);
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeOnScroll(JNIEnv *, jclass, jdouble distanceX, jdouble distanceY)
{
  g_framework->Scroll(distanceX, distanceY);
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeOnScale(JNIEnv *, jclass, jdouble factor, jdouble focusX,
                                                          jdouble focusY, jboolean isAnim)
{
  g_framework->Scale(factor, {focusX, focusY}, isAnim);
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeOnTouch(JNIEnv *, jclass, jint action, jint id1, jfloat x1, jfloat y1,
                                                          jint id2, jfloat x2, jfloat y2, jint maskedPointer)
{
  g_framework->Touch(action, android::Framework::Finger(id1, x1, y1), android::Framework::Finger(id2, x2, y2),
                     maskedPointer);
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeStorageConnected(JNIEnv *, jclass)
{
  android::Platform::Instance().OnExternalStorageStatusChanged(true);
  g_framework->AddLocalMaps();
}

JNIEXPORT void Java_app_organicmaps_sdk_Map_nativeStorageDisconnected(JNIEnv *, jclass)
{
  android::Platform::Instance().OnExternalStorageStatusChanged(false);
  g_framework->RemoveLocalMaps();
}
}  // extern "C"
