package org.timetrace.app

import android.app.usage.UsageEvents.Event
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class UsageTimelineTest {
    @Test fun exportIsOneV1ObjectPerLine() {
        val segment = Segment("android:org.example.reader", 1792981800000, 1792985400000)
        val lines = listOf(segment).toJsonl("demo-phone")
        assertEquals("", emptyList<Segment>().toJsonl("demo-phone"))
        assertEquals(1, lines.count { it == '\n' })
        assertTrue(lines.endsWith("\n"))
        val row = JSONObject(lines)
        assertEquals(7, row.length())
        assertEquals(segment.stableId("demo-phone"), row.getString("segment_id"))
        assertEquals("demo-phone", row.getString("device_id"))
        assertEquals(segment.appId, row.getString("app_id"))
        assertEquals(segment.start, row.getLong("start_ms"))
        assertEquals(segment.end, row.getLong("end_ms"))
        assertEquals("android_usage_events", row.getString("source"))
        assertEquals("observed", row.getString("confidence"))
    }

    @Test fun shortSwitchIsNotBridgedOrDoubleCounted() {
        val timeline = UsageTimeline()
        timeline.accept(Event.ACTIVITY_RESUMED, 100, "a")
        timeline.accept(Event.ACTIVITY_RESUMED, 200, "b")
        timeline.accept(Event.ACTIVITY_PAUSED, 220, "a")
        timeline.accept(Event.ACTIVITY_RESUMED, 300, "a")
        timeline.accept(Event.ACTIVITY_PAUSED, 400, "a")
        assertEquals(listOf(Segment("android:a", 100, 200), Segment("android:b", 200, 300),
            Segment("android:a", 300, 400)), timeline.completed)
    }

    @Test fun lateStopFromAnotherActivityDoesNotCloseTheForeground() {
        val timeline = UsageTimeline()
        timeline.accept(Event.ACTIVITY_RESUMED, 10, "a", "First")
        timeline.accept(Event.ACTIVITY_RESUMED, 20, "a", "Second")
        timeline.accept(Event.ACTIVITY_STOPPED, 30, "a", "First")
        timeline.accept(Event.ACTIVITY_PAUSED, 40, "a", "Second")
        assertEquals(listOf(Segment("android:a", 10, 40)), timeline.completed)
    }

    @Test fun screenAndKeyguardAreIndependent() {
        val timeline = UsageTimeline()
        timeline.accept(Event.ACTIVITY_RESUMED, 1, "a")
        timeline.accept(Event.SCREEN_NON_INTERACTIVE, 2)
        timeline.accept(Event.ACTIVITY_RESUMED, 3, "a")
        timeline.accept(Event.KEYGUARD_SHOWN, 4)
        timeline.accept(Event.SCREEN_INTERACTIVE, 5)
        timeline.accept(Event.ACTIVITY_RESUMED, 6, "a")
        timeline.accept(Event.KEYGUARD_HIDDEN, 7)
        timeline.accept(Event.ACTIVITY_RESUMED, 8, "a")
        timeline.accept(Event.ACTIVITY_PAUSED, 9, "a")
        assertEquals(listOf(Segment("android:a", 1, 2), Segment("android:a", 8, 9)),
            timeline.completed)
    }

    @Test fun restartDropsUnclosedEventsAndShutdownStopsCollection() {
        val timeline = UsageTimeline()
        timeline.accept(Event.ACTIVITY_RESUMED, 1, "a")
        timeline.accept(Event.DEVICE_STARTUP, 1000)
        timeline.accept(Event.ACTIVITY_RESUMED, 1010, "b")
        timeline.accept(Event.DEVICE_SHUTDOWN, 1050)
        timeline.accept(Event.ACTIVITY_RESUMED, 1070, "c")
        timeline.accept(Event.ACTIVITY_STOPPED, 1080, "c")
        timeline.accept(Event.DEVICE_STARTUP, 2000)
        timeline.accept(Event.ACTIVITY_RESUMED, 2100, "d")
        assertEquals(listOf(Segment("android:b", 1010, 1050)), timeline.completed)
    }

    @Test fun noNegativeZeroOpenOrOutOfOrderIntervals() {
        val timeline = UsageTimeline()
        timeline.accept(Event.ACTIVITY_RESUMED, -1, "a")
        timeline.accept(Event.ACTIVITY_RESUMED, 0, "")
        timeline.accept(Event.ACTIVITY_RESUMED, 10, "b")
        timeline.accept(Event.ACTIVITY_STOPPED, 10, "b")
        timeline.accept(Event.ACTIVITY_RESUMED, 20, "c")
        timeline.accept(Event.ACTIVITY_PAUSED, 15, "c")
        assertTrue(timeline.completed.isEmpty())
    }

    @Test fun stableIdsAreRepeatableAndDeviceScoped() {
        val segment = Segment("android:test", 1, 30)
        assertEquals(segment.stableId("x"), segment.copy().stableId("x"))
        assertTrue(segment.stableId("x").matches(Regex("[0-9a-f]{64}")))
        assertNotEquals(segment.stableId("x"), segment.stableId("y"))
        assertNotEquals(segment.stableId("x"), segment.copy(end = 31).stableId("x"))
    }
}
