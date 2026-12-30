# ActivitySegment v1

双端均导出 UTF-8 JSONL，每个非空行一个 JSON 对象。字段集合固定，格式以 [JSON Schema](activity-segment.schema.json) 为准。导入工具兼容文件起始 BOM。用 [三条虚构记录](examples/demo.jsonl) 可以验证跨日切割和多设备重叠。

| 字段 | 约束与含义 |
| --- | --- |
| `segment_id` | 非空字符串，设备内唯一。Windows 用随机 GUID，Android 按设备、应用及起止时间生成稳定摘要 |
| `device_id` | 非空字符串，随机安装标识，不使用硬件序列号 |
| `app_id` | 非空字符串。Windows 形如 `windows:Editor.exe`，Android 形如 `android:org.example.reader` |
| `start_ms`, `end_ms` | Unix UTC 毫秒，十进制整数，满足 `0 <= start_ms < end_ms`，左闭右开 |
| `source` | `windows_foreground_poll` 或 `android_usage_events` |
| `confidence` | `observed` 或 `estimated` |

相同设备与区间 ID 重复时只保留第一条，内容冲突给出警告。同一设备、应用、开始和结束都相同的多条记录只计一次。先按显示时区裁切，再分别计算设备、应用与所有设备的时间并集。

v1 不接受额外字段、重复键和未定义枚举。新增同步序号、采集覆盖或内部状态时应保存在内部表或新版协议中，不能直接混入 v1 日志。日志包含应用和时间信息，请只用虚构样例提交测试。
