package app.organicmaps.intent.geo

import android.content.Intent
import android.net.Uri

internal fun getQueryParameters(intent: Intent): Map<String, String> {
    val query = intent.data?.encodedSchemeSpecificPart?.substringAfter('?', "") ?: return emptyMap()
    val parameters = mutableMapOf<String, String>()
    // Split before decoding so escaped separators remain part of their key or value.
    for (pair in query.split('&')) {
        if (pair.isEmpty()) continue
        val key = Uri.decode(pair.substringBefore('=').replace('+', ' '))
        if (key !in parameters) {
            parameters[key] = Uri.decode(pair.substringAfter('=', "").replace('+', ' '))
        }
    }
    return parameters
}
