package org.timetrace.app

import android.app.usage.UsageEvents.Event
import org.json.JSONObject
import java.security.MessageDigest

internal data class Segment(val appId: String, val start: Long, val end: Long) {
    init { require(start >= 0 && start < end) }

    fun stableId(device: String): String {
        val material = "$device|$appId|$start|$end"
        return MessageDigest.getInstance("SHA-256")
            .digest(material.toByteArray(Charsets.UTF_8))
            .joinToString("") { "%02x".format(it.toInt() and 255) }
    }
}

internal fun List<Segment>.toJsonl(device: String): String = buildString {
    for (segment in this@toJsonl) {
        val row = JSONObject().apply {
            put("segment_id", segment.stableId(device))
            put("device_id", device)
            put("app_id", segment.appId)
            put("start_ms", segment.start)
            put("end_ms", segment.end)
            put("source", "android_usage_events")
            put("confidence", "observed")
        }
        append(row.toString()).append('\n')
    }
}

/** Chronological events only. No guessed end at the query boundary or across a reboot. */
internal class UsageTimeline {
    private val intervals = mutableListOf<Segment>()
    val completed: List<Segment> get() = intervals
    private var app: String? = null
    private var activity: String? = null
    private var start = 0L
    private var last = -1L
    private var interactive = true
    private var locked = false
    private var shutdown = false

    private fun close(at: Long) {
        val previous = app
        if (previous != null && start < at) {
            intervals.add(Segment("android:$previous", start, at))
        }
        app = null
        activity = null
    }

    fun accept(type: Int, at: Long, pkg: String? = null, className: String? = null) {
        if (at < 0 || at < last) return
        last = at
        when (type) {
            Event.DEVICE_SHUTDOWN -> {
                close(at)
                shutdown = true
            }
            Event.DEVICE_STARTUP -> {
                app = null
                activity = null
                interactive = true
                locked = false
                shutdown = false
            }
            Event.SCREEN_NON_INTERACTIVE -> {
                close(at)
                interactive = false
            }
            Event.SCREEN_INTERACTIVE -> interactive = true
            Event.KEYGUARD_SHOWN -> {
                close(at)
                locked = true
            }
            Event.KEYGUARD_HIDDEN -> locked = false
            Event.ACTIVITY_RESUMED -> {
                if (shutdown || locked || !interactive || pkg.isNullOrBlank()) return
                if (app != pkg) {
                    close(at)
                    app = pkg
                    start = at
                }
                activity = className
            }
            Event.ACTIVITY_PAUSED, Event.ACTIVITY_STOPPED -> {
                if (pkg == app && (activity == null || className == null || activity == className)) {
                    close(at)
                }
            }
        }
    }
}
