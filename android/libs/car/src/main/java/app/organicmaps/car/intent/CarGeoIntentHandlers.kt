@file:JvmName("CarGeoIntentHandlers")

package app.organicmaps.car.intent

import app.organicmaps.intent.geo.GeoIntentProcessor
import app.organicmaps.intent.geo.handlers.DefaultAvoidActionHandler
import app.organicmaps.intent.geo.handlers.DefaultReportActionHandler

/**
 * Creates the processor of navigation, search and custom action intents, e.g. from a voice assistant.
 * Traffic, alternative routes, reports and spoken route information aren't supported.
 */
fun createGeoIntentProcessor(context: CarIntentContext): GeoIntentProcessor {
    val navigation = CarNavigationActionHandler(context)
    return GeoIntentProcessor(
        DefaultAvoidActionHandler(),
        CarControlActionHandler(context),
        navigation,
        DefaultReportActionHandler(),
        CarSearchActionHandler(context, navigation),
        CarVoiceActionHandler(context),
    )
}
