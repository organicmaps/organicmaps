package app.organicmaps.sdk.routing;

import static org.junit.Assert.assertEquals;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.verifyNoInteractions;

import app.organicmaps.sdk.Router;
import app.organicmaps.sdk.util.log.Logger;
import java.util.function.Consumer;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.mockito.MockedStatic;

public class RoutingControllerContainerTest
{
  private static final String[] MISSING_MAPS = {"Poland_Lodz Voivodeship"};
  private MockedStatic<Logger> mLogger;

  @Before
  public void mockLogger()
  {
    mLogger = mockStatic(Logger.class);
  }

  @After
  public void restoreLogger()
  {
    mLogger.close();
  }

  private static class TestRoutingController extends RoutingController
  {
    @Override
    public Router getLastRouterType()
    {
      return Router.Vehicle;
    }
  }

  @Test
  public void replacedContainerCannotDetachItsReplacement()
  {
    final RoutingController controller = new TestRoutingController();
    final RoutingController.Container previous = mock(RoutingController.Container.class);
    final RoutingController.Container current = mock(RoutingController.Container.class);
    controller.attach(previous);
    controller.attach(current);
    controller.detach(previous);
    controller.restore();

    verify(current).updateMenu();
    verify(previous, never()).updateMenu();
  }

  @Test
  public void currentContainerCanDetachItself()
  {
    final RoutingController controller = new TestRoutingController();
    final RoutingController.Container current = mock(RoutingController.Container.class);
    controller.attach(current);
    controller.restore();
    verify(current).updateMenu();

    controller.detach(current);
    controller.restore();

    verify(current, times(1)).updateMenu();
  }

  @Test
  public void replacedContainersSavedStateDoesNotDeferReplacementResults()
  {
    final RoutingController controller = new TestRoutingController();
    final RoutingController.Container previous = mock(RoutingController.Container.class);
    final RoutingController.Container current = mock(RoutingController.Container.class);
    controller.attach(previous);
    controller.onSaveState(previous);
    controller.attach(current);
    controller.restore();
    controller.onSaveState(previous);
    controller.getRoutingListenerForTesting().onRoutingEvent(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS, null);

    verify(current).onRouteBuildError(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS, null);
    verify(previous, never()).onRouteBuildError(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS, null);
  }

  @Test
  public void currentContainersSavedStateDefersItsLatestErrorAndReportUntilRestore()
  {
    final RoutingController controller = new TestRoutingController();
    final RoutingController.Container current = mock(RoutingController.Container.class);
    final RoutingListener listener = controller.getRoutingListenerForTesting();
    final String[] noMaps = new String[0];
    final String report = "Routing error: InternalError";
    controller.attach(current);

    controller.onSaveState(current);
    listener.onRoutingEvent(ResultCodes.INTERNAL_ERROR, noMaps, report);
    verify(current, never()).onRouteBuildError(ResultCodes.INTERNAL_ERROR, noMaps, report);
    controller.restore();
    controller.restore();
    verify(current).onRouteBuildError(ResultCodes.INTERNAL_ERROR, noMaps, report);
    assertEquals(RoutingController.BuildState.ERROR, controller.getBuildState());

    controller.onSaveState(current);
    listener.onRoutingEvent(ResultCodes.INTERNAL_ERROR, noMaps, report);
    listener.onRoutingEvent(ResultCodes.START_POINT_NOT_FOUND, noMaps, null);
    verify(current, never()).onRouteBuildError(ResultCodes.START_POINT_NOT_FOUND, noMaps, null);
    controller.restore();
    controller.restore();
    verify(current).onRouteBuildError(ResultCodes.INTERNAL_ERROR, noMaps, report);
    verify(current).onRouteBuildError(ResultCodes.START_POINT_NOT_FOUND, noMaps, null);
  }

  @Test
  public void lateCallbacksWithoutAnAttachedContainerDoNotDeferFutureResults()
  {
    final RoutingController controller = new TestRoutingController();
    final RoutingController.Container previous = mock(RoutingController.Container.class);
    final RoutingController.Container current = mock(RoutingController.Container.class);
    controller.attach(previous);
    controller.detach(previous);
    controller.onSaveState(previous);
    controller.detach(previous);
    controller.attach(current);
    controller.getRoutingListenerForTesting().onRoutingEvent(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS, null);

    verify(current).onRouteBuildError(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS, null);
    verify(previous, never()).onRouteBuildError(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS, null);
  }

  @Test
  public void navigationPresentationCanDetachBeforeItsSuccessorAttaches()
  {
    final RoutingController controller = new TestRoutingController();
    final RoutingController.Container previous = mock(RoutingController.Container.class);
    final RoutingController.Container current = mock(RoutingController.Container.class);
    controller.attach(previous);
    doAnswer(invocation -> {
      controller.detach(previous);
      return null;
    })
        .when(previous)
        .showNavigation(true);

    controller.startNavigation();
    controller.getRoutingListenerForTesting().onRoutingEvent(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS, null);
    controller.attach(current);
    controller.restore();

    verify(previous, never()).onNavigationStarted();
    verify(current).onRouteBuildError(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS, null);
  }

  @Test
  public void navigationPresentationDoesNotNotifyAReplacementHost()
  {
    final RoutingController controller = new TestRoutingController();
    final RoutingController.Container previous = mock(RoutingController.Container.class);
    final RoutingController.Container current = mock(RoutingController.Container.class);
    controller.attach(previous);
    doAnswer(invocation -> {
      controller.attach(current);
      return null;
    })
        .when(previous)
        .showNavigation(true);

    controller.startNavigation();

    verify(previous).showNavigation(true);
    verify(previous, never()).onNavigationStarted();
    verify(current, never()).onNavigationStarted();
  }

  @Test
  public void restoringCanDetachThePresentingContainer()
  {
    final RoutingController controller = new TestRoutingController();
    final RoutingController.Container previous = mock(RoutingController.Container.class);
    controller.attach(previous);
    doAnswer(invocation -> {
      controller.detach(previous);
      return null;
    })
        .when(previous)
        .showNavigation(false);

    controller.restore();

    verify(previous).showNavigation(false);
    verify(previous, never()).updateMenu();
  }

  @Test
  public void restoringDoesNotUpdateAReentrantReplacementBeforeItRestores()
  {
    final RoutingController.Container previous =
        assertReplacementPreservesQueuedResult(container -> container.showNavigation(false));
    verify(previous, never()).updateMenu();
  }

  @Test
  public void restoringPlanningCannotConsumeItsSuccessorsQueuedResult()
  {
    final RoutingController.Container previous =
        assertReplacementPreservesQueuedResult(container -> container.showRoutePlan(true));
    verify(previous, never()).showNavigation(false);
  }

  @Test
  public void restoringMenuCannotConsumeItsSuccessorsQueuedResult()
  {
    final RoutingController.Container previous =
        assertReplacementPreservesQueuedResult(RoutingController.Container::updateMenu);
    verify(previous, never()).updateBuildProgress(anyInt(), any());
  }

  @Test
  public void restoringProgressCannotConsumeItsSuccessorsQueuedResult()
  {
    final RoutingController.Container previous =
        assertReplacementPreservesQueuedResult(container -> container.updateBuildProgress(anyInt(), any()));
    verify(previous, never()).onRouteBuildError(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS, null);
  }

  private static RoutingController.Container assertReplacementPreservesQueuedResult(
      Consumer<RoutingController.Container> replacementTrigger)
  {
    final RoutingController controller = new TestRoutingController() {
      @Override
      public boolean isPlanning()
      {
        return true;
      }
    };
    final RoutingController.Container previous = mock(RoutingController.Container.class);
    final RoutingController.Container current = mock(RoutingController.Container.class);
    cacheBuildError(controller, previous);
    replacementTrigger.accept(doAnswer(invocation -> {
                                controller.attach(current);
                                return null;
                              }).when(previous));

    controller.restore();
    verifyNoInteractions(current);
    controller.restore();
    controller.restore();

    verify(current).onRouteBuildError(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS, null);
    return previous;
  }

  private static void cacheBuildError(RoutingController controller, RoutingController.Container container)
  {
    controller.attach(container);
    controller.onSaveState(container);
    controller.getRoutingListenerForTesting().onRoutingEvent(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS, null);
  }
}
