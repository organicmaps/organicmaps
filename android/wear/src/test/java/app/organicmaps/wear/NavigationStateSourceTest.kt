package app.organicmaps.wear

import com.google.android.gms.wearable.Node
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import org.mockito.Mockito.mock
import org.mockito.Mockito.`when`

class NavigationStateSourceTest {
    @Test
    fun emptyCollectionHasNoCompanion() {
        assertNull(NavigationStateSource.selectCompanion(emptyList()))
    }

    @Test
    fun nearbyNodeWins() {
        val remote = node("a", false)
        val nearby = node("z", true)

        assertEquals(nearby, NavigationStateSource.selectCompanion(listOf(remote, nearby)))
    }

    @Test
    fun nodeIdMakesSelectionDeterministic() {
        val first = node("a", true)
        val second = node("b", true)

        assertEquals(first, NavigationStateSource.selectCompanion(listOf(second, first)))
        assertEquals(first, NavigationStateSource.selectCompanion(listOf(first, second)))
    }

    private fun node(id: String, nearby: Boolean): Node {
        val node = mock(Node::class.java)
        `when`(node.id).thenReturn(id)
        `when`(node.isNearby).thenReturn(nearby)
        return node
    }
}
