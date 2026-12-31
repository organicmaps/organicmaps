@file:JvmName("AreaNames")

package app.organicmaps.bookmarks

import android.content.Context
import app.organicmaps.R
import app.organicmaps.sdk.bookmarks.data.AreaInfo

fun AreaInfo.displayName(context: Context): String = name.ifEmpty { context.getString(R.string.unnamed_area) }
