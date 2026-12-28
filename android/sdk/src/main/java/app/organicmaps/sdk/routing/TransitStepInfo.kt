package app.organicmaps.sdk.routing

import androidx.annotation.Keep

// Constructor parameter order and JVM types match CreateTransitStepInfoArray in RoutingJni.cpp.
@Keep
@Suppress("LongParameterList")
class TransitStepInfo private constructor(
    typeIndex: Int,
    val distance: String? = null,
    val distanceUnits: String? = null,
    val timeInSec: Int = 0,
    val number: String? = null,
    val color: Int = 0,
    val intermediateIndex: Int = -1,
    /** Boarding through alighting, including unnamed stops. Empty outside transit rides. */
    val stopNames: Array<String> = emptyArray(),
    /** The routed line. [number] can include parallel lines with different stops. */
    val lineNumber: String? = null,
) {
    val type = TransitStepType.entries[typeIndex]

    companion object {
        @JvmStatic
        fun intermediatePoint(intermediateIndex: Int) =
            TransitStepInfo(TransitStepType.INTERMEDIATE_POINT.ordinal, intermediateIndex = intermediateIndex)

        @JvmStatic
        fun ruler(distance: String, distanceUnits: String) =
            TransitStepInfo(TransitStepType.RULER.ordinal, distance, distanceUnits)
    }
}
