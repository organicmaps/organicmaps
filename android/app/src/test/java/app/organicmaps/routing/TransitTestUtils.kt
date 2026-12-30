package app.organicmaps.routing

import app.organicmaps.sdk.routing.TransitStepInfo
import app.organicmaps.sdk.routing.TransitStepType

// The only constructor is private and called from JNI.
internal fun transitStep(
    type: TransitStepType,
    number: String = "",
    startStop: String? = null,
    endStop: String? = null,
): TransitStepInfo {
    val ctor = TransitStepInfo::class.java.declaredConstructors.single()
    ctor.isAccessible = true
    return ctor.newInstance(
        type.ordinal, "", "", 0, number, 0xffaa0000.toInt(), 0, startStop, endStop, 0, null, number,
    ) as TransitStepInfo
}
