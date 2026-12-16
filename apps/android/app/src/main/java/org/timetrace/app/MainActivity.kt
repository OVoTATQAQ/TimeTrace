package org.timetrace.app

import android.app.Activity
import android.app.AppOpsManager
import android.app.usage.UsageEvents
import android.app.usage.UsageStatsManager
import android.content.ActivityNotFoundException
import android.content.Intent
import android.os.Bundle
import android.os.Process
import android.provider.Settings
import android.util.AtomicFile
import android.view.Gravity
import android.view.ViewGroup
import android.view.WindowInsets
import android.os.Build
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import org.json.JSONObject
import java.io.File
import java.util.UUID
import java.util.concurrent.Executors

/**
 * Android collector MVP:
 * - User manually grants Usage Access in Android Settings.
 * - Reads completed foreground-app intervals in the last 24 hours.
 * - Persists a JSONL snapshot privately and exports it via Android's file picker.
 * No Accessibility Service, VPN, screenshot, contacts or Internet permission.
 */
class MainActivity : Activity() {
    companion object {
        private const val CREATE_DOCUMENT_REQUEST = 42
        // One queue for this process, including Activity recreation during a read.
        private val io = Executors.newSingleThreadExecutor()
        private const val DAY_MS = 24L * 60 * 60 * 1000
    }

    private lateinit var status: TextView
    private lateinit var exportButton: Button
    private lateinit var readButton: Button
    private val snapshot by lazy { AtomicFile(File(filesDir, "segments.jsonl")) }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val padding = (20 * resources.displayMetrics.density).toInt()
        val layout = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(padding, padding, padding, padding)
        }
        val title = TextView(this).apply {
            setText(R.string.title)
            textSize = 22f
        }
        layout.addView(title)
        val notice = TextView(this).apply {
            setText(R.string.notice)
            textSize = 14f
            setPadding(0, 12, 0, 16)
        }
        layout.addView(notice)
        layout.addView(makeButton(getString(R.string.open_settings)) {
            try {
                startActivity(Intent(Settings.ACTION_USAGE_ACCESS_SETTINGS))
            } catch (_: ActivityNotFoundException) {
                status.setText(R.string.settings_unavailable)
            }
        })
        readButton = makeButton(getString(R.string.read_usage)) { readUsage() }
        layout.addView(readButton)
        exportButton = makeButton(getString(R.string.export_jsonl)) { exportSnapshot() }.apply {
            isEnabled = false
        }
        layout.addView(exportButton)
        status = TextView(this).apply {
            textSize = 14f
            setPadding(0, 18, 0, 0)
        }
        layout.addView(status)
        val scroll = ScrollView(this)
        scroll.addView(layout)
        if (Build.VERSION.SDK_INT >= 35) {
            scroll.setOnApplyWindowInsetsListener { view, insets ->
                val edges = insets.getInsets(WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout())
                view.setPadding(edges.left, edges.top, edges.right, edges.bottom)
                insets
            }
        }
        setContentView(scroll)
    }

    override fun onResume() {
        super.onResume()
        if (readButton.isEnabled) {
            exportButton.isEnabled = snapshot.baseFile.length() > 0
            if (!hasUsageAccess()) status.setText(R.string.access_required)
            else if (status.text.isEmpty() || status.text == getString(R.string.access_required)) {
                status.setText(R.string.access_ready)
            }
        }
    }

    private fun makeButton(label: String, action: () -> Unit): Button = Button(this).apply {
        text = label
        isAllCaps = false
        setOnClickListener { action() }
        layoutParams = LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT
        )
        gravity = Gravity.CENTER
    }

    private fun hasUsageAccess(): Boolean {
        val ops = getSystemService(APP_OPS_SERVICE) as AppOpsManager
        return ops.unsafeCheckOpNoThrow(
            AppOpsManager.OPSTR_GET_USAGE_STATS, Process.myUid(), packageName
        ) == AppOpsManager.MODE_ALLOWED
    }

    private fun deviceId(): String {
        val prefs = getSharedPreferences("device", MODE_PRIVATE)
        prefs.getString("id", null)?.let { return it }
        val id = UUID.randomUUID().toString()
        if (!prefs.edit().putString("id", id).commit()) {
            throw IllegalStateException("无法保存设备标识")
        }
        return id
    }

    private fun readUsage() {
        if (!hasUsageAccess()) {
            status.setText(R.string.access_required)
            return
        }
        status.setText(R.string.reading)
        readButton.isEnabled = false
        exportButton.isEnabled = false
        io.execute {
            try {
                val end = System.currentTimeMillis()
                val segments = queryCompletedSegments(end - DAY_MS, end)
                val lines = toJsonl(segments)
                check(hasUsageAccess()) { "读取期间使用情况访问权限已关闭。" }
                val output = snapshot.startWrite()
                try {
                    output.write(lines.toByteArray(Charsets.UTF_8))
                    snapshot.finishWrite(output)
                } catch (error: Exception) {
                    snapshot.failWrite(output)
                    throw error
                }
                val group = segments.groupBy { it.appId }.mapValues { entry ->
                    entry.value.sumOf { it.end - it.start }
                }.toList().sortedByDescending { it.second }
                runOnUiThread {
                    if (isDestroyed) return@runOnUiThread
                    status.text = buildString {
                        if (segments.isEmpty()) append(getString(R.string.no_data))
                        else append(getString(R.string.read_count, segments.size))
                        for ((app, duration) in group.take(20)) {
                            append(getString(R.string.row, app, duration / 60_000.0))
                        }
                        append(getString(R.string.coverage))
                    }
                }
            } catch (_: Exception) {
                runOnUiThread {
                    if (!isDestroyed) status.setText(R.string.read_failed)
                }
            } finally {
                runOnUiThread {
                    if (!isDestroyed) {
                        readButton.isEnabled = true
                        exportButton.isEnabled = snapshot.baseFile.length() > 0
                    }
                }
            }
        }
    }

    private fun queryCompletedSegments(begin: Long, end: Long): List<Segment> {
        val manager = getSystemService(USAGE_STATS_SERVICE) as UsageStatsManager
        val events = manager.queryEvents(begin, end) ?: error("系统暂时无法提供使用记录，请解锁后重试")
        val item = UsageEvents.Event()
        val timeline = UsageTimeline()
        while (events.getNextEvent(item)) {
            if (item.timeStamp in begin until end) {
                timeline.accept(item.eventType, item.timeStamp, item.packageName, item.className)
            }
        }
        return timeline.completed
    }

    private fun toJsonl(segments: List<Segment>): String {
        val device = deviceId()
        return segments.joinToString(separator = "\n", postfix = if (segments.isEmpty()) "" else "\n") {
            JSONObject().apply {
                put("segment_id", it.stableId(device))
                put("device_id", device)
                put("app_id", it.appId)
                put("start_ms", it.start)
                put("end_ms", it.end)
                put("source", "android_usage_events")
                put("confidence", "observed")
            }.toString()
        }
    }

    private fun exportSnapshot() {
        if (snapshot.baseFile.length() == 0L) {
            Toast.makeText(this, R.string.read_first, Toast.LENGTH_SHORT).show()
            return
        }
        val intent = Intent(Intent.ACTION_CREATE_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "application/x-ndjson"
            putExtra(Intent.EXTRA_TITLE, "timetrace-android.jsonl")
        }
        try {
            startActivityForResult(intent, CREATE_DOCUMENT_REQUEST)
        } catch (_: ActivityNotFoundException) {
            status.setText(R.string.picker_unavailable)
        }
    }

    @Deprecated("Activity result API is sufficient for this proof-of-concept")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode != CREATE_DOCUMENT_REQUEST || resultCode != RESULT_OK) return
        val uri = data?.data ?: return
        io.execute {
            val message = try {
                snapshot.openRead().use { input ->
                    check(input.channel.size() > 0) { "快照为空，请重新读取" }
                    val output = contentResolver.openOutputStream(uri, "wt") ?: error("无法打开导出位置")
                    output.use { input.copyTo(it) }
                }
                R.string.export_ok
            } catch (_: Exception) {
                R.string.export_failed
            }
            runOnUiThread { Toast.makeText(applicationContext, message, Toast.LENGTH_LONG).show() }
        }
    }
}
