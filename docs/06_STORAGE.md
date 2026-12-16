# Windows 本地记录与离线交换

本版的 Windows 采集器把时间区间写到 SQLite。已有 JSONL 可以保留，Android 导出格式和 Python 统计命令仍可使用。没有后台服务、云账号或自动局域网传输。

## 不采集真实使用情况的试用方法

进入包含 `timetrace-collector.exe` 和 `demo.jsonl` 的解压目录，打开 PowerShell。以下所有命令都使用独立的 `trial` 数据目录。导入、查询、导出均不启动采集器。

```powershell
.\timetrace-collector.exe import demo.jsonl --data-dir .\trial
.\timetrace-collector.exe report --date 2026-10-26 --tz-offset +08:00 --data-dir .\trial
.\timetrace-collector.exe report --app windows:Editor.exe --device demo-pc --data-dir .\trial
.\timetrace-collector.exe report --from-ms 1792976400000 --to-ms 1792985400000 --data-dir .\trial
.\timetrace-collector.exe export backup.jsonl --data-dir .\trial
.\timetrace-collector.exe export sheet.csv --data-dir .\trial
```

第一份报告应包含 3 条记录，累计 11,400,000 毫秒，去重 9,600,000 毫秒，重复计入 1,800,000 毫秒。再次导入同一文件应显示 3 条重复，统计不变。导出拒绝覆盖同名文件，请为下一次导出指定新文件名。

## 日常使用

- 直接运行 EXE 或传入 `collect` **立即开始**采集。按 Ctrl+C 正常停止。每个 Windows 会话只允许一个 TimeTrace 采集器记录。
- 省略 `--data-dir` 时，使用 `%LOCALAPPDATA%\TimeTrace`。主库为 `timetrace.sqlite3`，设备 ID 沿用 `device_id.txt`。运行时可能同时存在 `-wal`、`-shm` 文件。请勿在运行时单独复制或删除主库文件。
- 在同一个数据目录首次开始采集时，自动尝试读取已有的 `segments.jsonl`。迁移标志和有效区间在同一事务提交。原文件不会被重写，已迁移的文件不会在下次启动时再次补入。旧版后续写入的记录、修好的坏行或其他手机快照需要手动 `import`。
- 设备安装 ID 损坏时会停止采集。先备份整个目录并检查文件，避免把原有记录关联到另一个 ID。
- 使用 `import 手机文件.jsonl` 导入手机快照。用 `report --date YYYY-MM-DD` 按日查询，或用 `--from-ms` 和 `--to-ms` 指定 UTC 毫秒范围。日期默认采用固定 UTC+08:00，可用 `--tz-offset Z` 或 `--tz-offset -05:00` 显式指定。应用和设备 ID 精确匹配。空白范围和不存在的日期被拒绝。
- `report` 的键和毫秒口径与 Python 相同。导出只筛选与范围相交的记录，**保留整段原始边界和 ID**，跨午夜记录可能超出所选日期。CSV 带 UTF-8 BOM，会为有公式风险的标签加单引号。保真备份请使用 JSONL。
- 采集器不读取窗口标题、按键内容或屏幕图像。Windows 会话未连接、输入桌面不可访问、空闲达到阈值或进程不可识别时，保守地停止计时。默认阈值 120 秒，暂停看视频也可能被判断为空闲。桌面状态按秒查询，短于采样间隔的切换可能被遗漏。

## 数据库和恢复

| 机制 | 行为 |
| --- | --- |
| 数据库归属与迁移 | 使用 `application_id` 和 `user_version`。版本 1 包含活动表、时间索引与元数据，版本 2 增加检查点、重复 ID 映射、偏好和排除列表。拒绝未知数据库和高版本，迁移失败回滚 |
| 写入和恢复 | WAL、FULL 同步、5 秒锁等待。应用切换、停止或约 30 秒提交一段。约每 5 秒保存一次活动进度，完成记录和清除检查点使用同一事务 |
| 中断 | 下次开始记录时最多恢复到上次已存的观测时间。进程退出到重启之间不补时。突发终止仍可能少记最后几秒，磁盘故障或系统强制关机可能造成更大缺口 |
| 幂等性 | 同一设备和记录 ID 内容不同时报告冲突。同设备、应用及时间边界相同的重复区间只计一次。保留别名，防止同一 ID 以后被悄悄重用 |
| 文件限制 | 导入按行处理，单行最多 1 MiB。拒绝非 UTF-8、NUL、额外字段、重复键、非整数时间戳和越界的 64 位整数。缺损行与冲突行会跳过并报告前 10 个行号。读盘中断或数据库错误回滚整批 |
| 退出状态 | 成功为 0，参数、文件或数据库错误为 1。手动导入有坏行或冲突为 2，其余合法记录已提交 |

## 构建和验收

使用 CMake 3.20+，首次配置会下载 [SQLite 3.55.0](https://www.sqlite.org/download.html) 和 [nlohmann/json 3.12.0](https://github.com/nlohmann/json/releases/tag/v3.12.0) 的源码并校验 SHA-256。可分别用 `FETCHCONTENT_SOURCE_DIR_SQLITE_SOURCE` 和 `FETCHCONTENT_SOURCE_DIR_JSON_SOURCE` 指向对应的已解压源码根目录。SQLite 按 [公共领域声明](https://sqlite.org/copyright.html) 使用，JSON 库采用 MIT 许可，打包时附带其许可证。

CTest 测试包含重复导入、旧库升级、回滚、损坏 ID、时间裁切和异常进程退出。配置时找到 Python 3.10+ 才启用 CLI 集成测试，CI 会提供解释器。集成测试只使用临时目录和虚构事件，将 1,200 条随机样本在三种时区、多种筛选条件下与 Python 交叉核验。真实系统锁屏、休眠和长期耗电还需要人工验证。
