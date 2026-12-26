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
        val owner = ActiveWearUiCapabilityRegistry.create(client)
        owner.activate(this)
        mainLooper.idleFor(1, TimeUnit.SECONDS)
        // Nothing to withdraw: the capability was never added.
        owner.deactivate(this)
        owner.activate(this)
        mainLooper.idle()
        verifyAddCount(2)

        // The retry of the first attempt, due in a second, is replaced by the retry of the second one.
        mainLooper.idleFor(3, TimeUnit.SECONDS)
        verifyAddCount(2)
        mainLooper.idleFor(1, TimeUnit.SECONDS)
        verifyAddCount(3)
    }

    private fun verifyAddCount(expected: Int) {
        verify(client, times(expected)).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
    }
}
