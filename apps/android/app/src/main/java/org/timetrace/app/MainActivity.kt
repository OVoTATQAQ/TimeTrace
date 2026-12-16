package org.timetrace.app

import android.app.Activity
import android.app.AppOpsManager
import android.app.usage.UsageEvents
import android.app.usage.UsageStatsManager
import android.content.Intent
import android.os.Bundle
import android.os.Process
import android.util.AtomicFile
import android.content.ActivityNotFoundException
import android.provider.Settings
import android.view.Gravity
import android.view.ViewGroup
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import org.json.JSONObject
import java.io.File
import java.util.concurrent.Executors
import java.util.UUID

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
        val layout = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(28, 28, 28, 28)
        }
        val title = TextView(this).apply {
            text = "TimeTrace Android  ·  采集原型"
            textSize = 22f
        }
        layout.addView(title)
        val notice = TextView(this).apply {
            text = "只读取应用使用事件，不记录屏幕内容或键盘输入。\n" +
                    "本版仅手动读取最近 24 小时，未实现自动后台采集。"
            textSize = 14f
            setPadding(0, 12, 0, 16)
        }
        layout.addView(notice)
        layout.addView(makeButton("1. 打开使用情况访问授权") {
            try {
                startActivity(Intent(Settings.ACTION_USAGE_ACCESS_SETTINGS))
            } catch (_: ActivityNotFoundException) {
                status.text = "请在系统设置中手动找到使用情况访问权限。"
            }
        })
        readButton = makeButton("2. 读取最近 24 小时") { readUsage() }
        layout.addView(readButton)
        exportButton = makeButton("3. 导出活动记录 JSONL") { exportSnapshot() }.apply {
            isEnabled = false
        }
        layout.addView(exportButton)
        status = TextView(this).apply {
            text = "请先在系统设置中为 TimeTrace 开启『使用情况访问』，再返回这里读取。"
            textSize = 14f
            setPadding(0, 18, 0, 0)
        }
        layout.addView(status)
        val scroll = ScrollView(this)
        scroll.addView(layout)
        setContentView(scroll)
        exportButton.isEnabled = snapshot.baseFile.length() > 0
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
        return ops.checkOpNoThrow(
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
            status.text = "未获得使用情况访问权限，请先前往系统设置授权。"
            return
        }
        status.text = "正在读取应用事件……"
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
                        append("完成：")
                        append(segments.size)
                        append(" 个已结束的使用区间。\n\n")
                        if (segments.isEmpty()) append("未发现完整区间；请实际切换应用并返回重试。\n")
                        for ((app, duration) in group.take(20)) {
                            append(app).append(" — ")
                                .append("%.1f".format(duration / 60_000.0))
                                .append(" 分钟\n")
                        }
                        append("\n说明：活跃但尚未结束的区间不会计入；")
                        append("历史起点之前已打开的应用可能缺少开始事件。")
                    }
                }
            } catch (ex: Exception) {
                runOnUiThread {
                    if (!isDestroyed) status.text = "读取失败：${ex.message}。已保留上次快照。"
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
            Toast.makeText(this, "请先读取活动记录", Toast.LENGTH_SHORT).show()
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
            status.text = "未找到可用的系统文件选择器。"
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
                "导出成功"
            } catch (ex: Exception) {
                "导出失败：${ex.message}"
            }
            runOnUiThread { Toast.makeText(applicationContext, message, Toast.LENGTH_LONG).show() }
        }
    }
}
