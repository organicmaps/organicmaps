package app.organicmaps.sdk.sound;

import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.app.Application;
import android.content.Intent;
import android.location.Location;
import android.os.Bundle;
import android.os.Looper;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import app.organicmaps.routing.NavigationService;
import app.organicmaps.routing.NavigationServiceStartTest;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.util.log.Logger;
import java.time.Duration;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.MockedStatic;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.android.controller.ServiceController;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;
import org.robolectric.annotation.LooperMode;
import org.robolectric.util.ReflectionHelpers;

@RunWith(RobolectricTestRunner.class)
@Config(
    sdk = 28, manifest = Config.NONE, application = Application.class,
    shadows = {NavigationServiceStartTest.ShadowOrganicMaps.class, NavigationServiceArrivalTest.ShadowFramework.class})
@LooperMode(LooperMode.Mode.PAUSED)
public class NavigationServiceArrivalTest
{
  @Implements(value = Framework.class, isInAndroidSdk = false)
  public static class ShadowFramework
  {
    private static String[] sNotifications;
    private static boolean sFinished;

    @Implementation
    protected static String[] nativeGenerateNotifications(boolean announceStreets)
    {
      return sNotifications;
    }

    @Implementation
    protected static boolean nativeIsRouteFinished()
    {
      return sFinished;
    }

    @Implementation
    protected static RoutingInfo nativeGetRouteFollowingInfo()
    {
      return null;
    }
  }

  private final TextToSpeech mTts = mock(TextToSpeech.class);
  private final RoutingController mRouting = mock(RoutingController.class);
  private MockedStatic<RoutingController> mControllers;
  private MockedStatic<app.organicmaps.sdk.util.Config.TTS> mVoiceConfig;
  private MockedStatic<Logger> mLogger;
  private ServiceController<NavigationService> mService;
  private UtteranceProgressListener mProgress;

  @Before
  public void setUp()
  {
    mLogger = mockStatic(Logger.class);
    mControllers = mockStatic(RoutingController.class);
    mControllers.when(RoutingController::get).thenReturn(mRouting);
    when(mRouting.isNavigating()).thenReturn(true);
    mVoiceConfig = mockStatic(app.organicmaps.sdk.util.Config.TTS.class);
    mVoiceConfig.when(app.organicmaps.sdk.util.Config.TTS::isEnabled).thenReturn(true);
    final AudioFocusManager focus = mock(AudioFocusManager.class);
    when(focus.requestAudioFocus()).thenReturn(true);
    ReflectionHelpers.setField(TtsPlayer.INSTANCE, "mAudioFocusManager", focus);
    ReflectionHelpers.setField(TtsPlayer.INSTANCE, "mTts", mTts);
    mProgress = ReflectionHelpers.getField(TtsPlayer.INSTANCE, "mUtteranceProgressListener");

    final OrganicMaps maps = mock(OrganicMaps.class);
    when(maps.getLocationHelper()).thenReturn(mock(LocationHelper.class));
    NavigationService.setOrganicMaps(maps);
    mService = Robolectric.buildService(NavigationService.class).create();
  }

  @After
  public void tearDown()
  {
    mService.destroy();
    ReflectionHelpers.setField(TtsPlayer.INSTANCE, "mTts", null);
    ReflectionHelpers.setField(TtsPlayer.INSTANCE, "mAudioFocusManager", null);
    mVoiceConfig.close();
    mControllers.close();
    mLogger.close();
  }

  @Test
  public void waitsForTheArrivalPromptQueuedOnTheFinishUpdate()
  {
    update(true, "You have arrived");
    verify(mRouting, never()).cancel();

    complete(utteranceId("You have arrived"));

    verify(mRouting).cancel();
  }

  @Test
  public void waitsForTheArrivalPromptQueuedOnThePreviousUpdate()
  {
    update(false, "You have arrived");
    update(true);
    verify(mRouting, never()).cancel();

    complete(utteranceId("You have arrived"));

    verify(mRouting).cancel();
  }

  @Test
  public void stopsWaitingIfTheEngineDoesNotReportCompletion()
  {
    update(true, "You have arrived");
    shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(9));
    verify(mRouting, never()).cancel();

    shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(1));

    verify(mTts).stop();
    verify(mRouting).cancel();
  }

  @Test
  public void finishesImmediatelyWhenOnlyAPreviewIsPlaying()
  {
    TtsPlayer.INSTANCE.speak("Voice preview");
    update(true);

    verify(mRouting).cancel();
  }

  @Test
  public void explicitCancellationStopsThePromptWithoutWaiting()
  {
    update(true, "You have arrived");
    final String id = utteranceId("You have arrived");

    mService.get().onStartCommand(new Intent("STOP_NAVIGATION"), 0, 1);
    complete(id);

    verify(mTts).stop();
    verify(mRouting).cancel();
  }

  @Test
  public void oldArrivalCompletionCannotCancelANewRoute()
  {
    final var listener = ArgumentCaptor.forClass(RoutingController.NavigationStateListener.class);
    verify(mRouting).addNavigationStateListener(listener.capture());
    update(true, "Old arrival prompt");
    final String oldId = utteranceId("Old arrival prompt");
    listener.getValue().onNavigationStateChanged(false);
    listener.getValue().onNavigationStateChanged(true);
    update(true, "New arrival prompt");

    complete(oldId);
    verify(mRouting, never()).cancel();

    complete(utteranceId("New arrival prompt"));
    verify(mRouting).cancel();
  }

  private void update(boolean finished, String... notifications)
  {
    ShadowFramework.sFinished = finished;
    ShadowFramework.sNotifications = notifications;
    mService.get().onLocationUpdated(new Location("test"));
  }

  private String utteranceId(String phrase)
  {
    final var id = ArgumentCaptor.forClass(String.class);
    verify(mTts).speak(eq(phrase), anyInt(), any(Bundle.class), id.capture());
    return id.getValue();
  }

  private void complete(String id)
  {
    mProgress.onDone(id);
    shadowOf(Looper.getMainLooper()).idle();
  }
}
