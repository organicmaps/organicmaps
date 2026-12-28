package app.organicmaps.routing;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.app.Application;
import android.content.DialogInterface;
import android.os.Bundle;
import androidx.fragment.app.FragmentActivity;
import androidx.fragment.app.FragmentManager;
import app.organicmaps.downloader.MapManagerHelper;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.routing.RoutingController;
import java.lang.reflect.Method;
import java.util.concurrent.atomic.AtomicReference;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.MockedStatic;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class, shadows = RoutingDownloadOwnershipTest.Storage.class)
public class RoutingDownloadOwnershipTest
{
  private static final String MAP = "Poland_Lodz Voivodeship";
  private static final long DOWNLOAD_SIZE = 10;

  @Implements(value = MapManager.class, isInAndroidSdk = false)
  public static class Storage
  {
    @Implementation
    protected static long nativeGetDownloadSize(String[] countries, boolean withTerrain)
    {
      return DOWNLOAD_SIZE;
    }
  }

  private final RoutingController mRouting = mock(RoutingController.class);
  // Keep the fragments attached without opening actual dialogs or starting downloads.
  private final FragmentActivity mActivity = Robolectric.buildActivity(FragmentActivity.class).create().get();
  private final FragmentManager mFragments = mActivity.getSupportFragmentManager();

  private void attach(BaseRoutingErrorDialogFragment dialog, long revision)
  {
    dialog.setArguments(BaseRoutingErrorDialogFragment.routeArguments(new String[] {MAP}, revision));
    mFragments.beginTransaction().add(dialog, dialog.getClass().getSimpleName()).commitNow();
  }

  private MockedStatic<RoutingController> planning(long revision)
  {
    when(mRouting.isPlanning()).thenReturn(true);
    when(mRouting.getRouteRevision()).thenReturn(revision);
    final MockedStatic<RoutingController> singleton = mockStatic(RoutingController.class);
    singleton.when(RoutingController::get).thenReturn(mRouting);
    return singleton;
  }

  private static void invoke(Object dialog, String method) throws ReflectiveOperationException
  {
    final Method callback = dialog.getClass().getDeclaredMethod(method);
    callback.setAccessible(true);
    callback.invoke(dialog);
  }

  @Test
  public void replacementRetiresBothDialogsWithoutCancellingTheNewPlan()
  {
    try (MockedStatic<RoutingController> singleton = planning(24))
    {
      final RoutingErrorDialogFragment prompt = new RoutingErrorDialogFragment();
      final RoutingMapsDownloadFragment download = new RoutingMapsDownloadFragment();
      attach(prompt, 23);
      attach(download, 23);
      prompt.mCancelled = true;
      download.mCancelled = true;
      RoutingErrorDialogFragment.retireObsoleteDialogs(mFragments);
      mFragments.executePendingTransactions();
      assertFalse(prompt.isAdded());
      assertFalse(download.isAdded());
      verify(mRouting, never()).cancel();
    }
  }

  @Test
  public void oldErrorsDoNotCancelTheReplacementWhenDismissed()
  {
    try (MockedStatic<RoutingController> singleton = planning(24))
    {
      final RoutingErrorDialogFragment prompt = new RoutingErrorDialogFragment();
      attach(prompt, 23);
      prompt.mCancelled = true;
      prompt.onDismiss(mock(DialogInterface.class));
      verify(mRouting, never()).cancel();
    }
  }

  @Test
  public void completedDownloadRebuildsOnlyItsOwnPlanAndOnlyOnce() throws ReflectiveOperationException
  {
    try (MockedStatic<RoutingController> singleton = planning(24))
    {
      final RoutingMapsDownloadFragment oldDownload = new RoutingMapsDownloadFragment();
      attach(oldDownload, 23);
      invoke(oldDownload, "finishIfComplete");
      verify(mRouting, never()).checkAndBuildRoute();

      final RoutingMapsDownloadFragment currentDownload = new RoutingMapsDownloadFragment();
      attach(currentDownload, 24);
      invoke(currentDownload, "finishIfComplete");
      invoke(currentDownload, "finishIfComplete");
      verify(mRouting).checkAndBuildRoute();
    }
  }

  @Test
  public void delayedMobileDataApprovalCannotStartTheObsoleteDownload() throws ReflectiveOperationException
  {
    try (MockedStatic<RoutingController> singleton = planning(23);
         MockedStatic<MapManagerHelper> downloads = mockStatic(MapManagerHelper.class))
    {
      final RoutingErrorDialogFragment prompt = new RoutingErrorDialogFragment();
      attach(prompt, 23);
      prompt.mMapsArray = new String[] {MAP};
      prompt.mMissingMaps.add(new CountryItem(MAP));
      final AtomicReference<Runnable> approval = new AtomicReference<>();
      downloads.when(() -> MapManagerHelper.warnOn3g(eq(mActivity), eq(DOWNLOAD_SIZE), any())).thenAnswer(call -> {
        approval.set(call.getArgument(2));
        return true;
      });
      invoke(prompt, "startDownload");
      assertNotNull(approval.get());

      when(mRouting.getRouteRevision()).thenReturn(24L);
      approval.get().run();
      mFragments.executePendingTransactions();
      assertFalse(mFragments.getFragments().stream().anyMatch(RoutingMapsDownloadFragment.class ::isInstance));
    }
  }
}
