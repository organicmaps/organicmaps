package app.organicmaps.wear

import android.os.Looper
import app.organicmaps.wear.protocol.WearNavigationData
import com.google.android.gms.tasks.Tasks
import com.google.android.gms.wearable.CapabilityClient
import java.util.concurrent.TimeUnit
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.Mockito.mock
import org.mockito.Mockito.times
import org.mockito.Mockito.verify
import org.mockito.Mockito.`when`
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.LooperMode

@RunWith(RobolectricTestRunner::class)
@LooperMode(LooperMode.Mode.PAUSED)
@Config(sdk = [35])
class ActiveWearUiCapabilityRegistryRobolectricTest {
    private val client = mock(CapabilityClient::class.java)
    private val mainLooper get() = shadowOf(Looper.getMainLooper())

    @Before
    fun setUp() {
        `when`(client.addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI))
            .thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
    }

    @Test
    fun failedChangeIsRetriedWithDelaysDoublingUpToAMinute() {
        ActiveWearUiCapabilityRegistry.create(client).activate(this)
        // The first attempt and the retries after 2, 4, 8, 16 and 32 s.
        mainLooper.idleFor(62, TimeUnit.SECONDS)
        verifyAddCount(6)

        mainLooper.idleFor(59, TimeUnit.SECONDS)
        verifyAddCount(6)
        mainLooper.idleFor(1, TimeUnit.SECONDS)
        verifyAddCount(7)
        mainLooper.idleFor(60, TimeUnit.SECONDS)
        verifyAddCount(8)
    }

    @Test
    fun changeOfWantedStateLeavesOneRetryScheduled() {
        val capability = WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI
        `when`(client.removeLocalCapability(capability))
            .thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
            .thenReturn(Tasks.forResult(null))
        val owner = ActiveWearUiCapabilityRegistry.create(client)
        owner.activate(this)
        mainLooper.idleFor(1, TimeUnit.SECONDS)
        // The failed add leaves the previous process's capability unknown.
        owner.deactivate(this)
        mainLooper.idle()
        verify(client).removeLocalCapability(capability)

        // The removal replaces the pending add retry and succeeds on its own retry.
        mainLooper.idleFor(3, TimeUnit.SECONDS)
        verify(client).removeLocalCapability(capability)
        mainLooper.idleFor(1, TimeUnit.MINUTES)
        verify(client, times(2)).removeLocalCapability(capability)
        verifyAddCount(1)
    }

    private fun verifyAddCount(expected: Int) {
        verify(client, times(expected)).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
    }
}
