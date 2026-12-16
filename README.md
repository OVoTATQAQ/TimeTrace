# TimeTrace

Windows 和 Android 的本地应用使用记录器。Windows 用 SQLite 持久化活动区间，Android 可手动导出 JSONL。电脑端支持导入、查询、导出和跨设备去重。

**v0.1.0-dev · 开发预览**　[构建记录](https://github.com/OVoTATQAQ/TimeTrace/actions/workflows/test.yml) · [隐私说明](PRIVACY.md) · [验证清单](docs/05_BUILD_AUDIT.md) · [Windows 数据库与查询](docs/06_STORAGE.md) · [开发路线图](docs/03_ROADMAP.md)

## 先用示例看看统计结果

在仓库根目录用 Python 3.10 以上版本运行，无需安装依赖或启动采集。

```powershell
python tools/merge_report.py protocol/examples/demo.jsonl --date 2026-10-26 --tz-offset +08:00
```

示例是三条虚构记录。按北京时间，电脑从前一天 23:50 持续到当天 00:10，早上 09:00–11:00 又使用了两小时。手机在 10:30–11:30 使用了一小时。

| 指标 | 结果 | 计算方式 |
| --- | ---: | --- |
| 电脑 | 130 分钟 | 午夜前的 10 分钟归前一天 |
| 手机 | 60 分钟 | 同一设备内重叠只算一次 |
| 设备累计 | 190 分钟 | 各设备用时相加 |
| 去重用时 | 160 分钟 | 至少一台设备活跃的时间 |
| 重复计入 | 30 分钟 | 设备累计减去重用时，双设备时就是重叠时间 |

同一应用按 `app_id` 取并集。多台设备同时活跃时，重复计入值可能大于重叠区间的实际长度。未观测到的时间不补算。协议见 [v1 字段说明](protocol/README.md)。

## 试用已有构建

打开 [GitHub Actions](https://github.com/OVoTATQAQ/TimeTrace/actions/workflows/test.yml)，选择与要试用的分支和提交一致、全部检查通过的一次运行，在页面底部的 **Artifacts** 下载并解压。下载通常需登录，产物保留 14 天。

| 下载项 | 用途 |
| --- | --- |
| `TimeTrace-Windows-x64` | Windows 10/11 x64 控制台程序 `timetrace-collector.exe`，没有安装或自启动步骤 |
| `TimeTrace-Android-debug` | Android 10+ 调试包 `app-debug.apk`，仅供测试 |
| `Android-reports` | JVM 单元测试和 Android Lint 报告 |

Windows 程序未做代码签名。APK 使用临时调试证书签名，不同构建可能无法直接覆盖安装。**卸载应用前先导出需要保留的快照。** 没有正式安装包、云账号或自动跨设备同步。

### Windows

在解压目录打开 PowerShell，运行 `.\timetrace-collector.exe` 即开始采集。切换几次应用后按 **Ctrl+C** 停止。数据写入 `%LOCALAPPDATA%\TimeTrace\timetrace.sqlite3`，随机安装标识保存在同目录的 `device_id.txt`。首次开始记录时尝试迁移原有 `segments.jsonl`，保留原文件。

- 每秒采样一次，记录可执行文件名和起止时间。窗口标题、完整路径、网址、输入内容和截图不会写入日志。
- 没有可识别的前台应用或键鼠空闲达到 120 秒会暂停计时。看视频时可能误判为空闲。程序切换或连续活动约 30 秒即写入一个区间。
- 采样间隔超过 5 秒或时钟回拨时，先前区间截到上一次采样。检测到会话断开或安全桌面时停止计时。未结束的区间约每 5 秒保存进度，重启时恢复到最后一次已保存的观察。

### Android

安装后，在系统「使用情况访问」中给 TimeTrace 授权，返回后点 **读取最近 24 小时**，再点 **导出上次快照为 JSONL**。用 USB 或自己选择的方式把导出文件放到电脑上。详见 [Android 构建与试用](apps/android/README.md)。

仅手动读取，成功读取会替换上次快照。撤权会停止后续读取，已保存的快照仍可导出。事件缺失、多窗口和系统时间变化都可能影响结果。前台时间不能直接代表专注程度。

### 合并自己的记录

```powershell
.\timetrace-collector.exe import ".\timetrace-android.jsonl"
.\timetrace-collector.exe report --date 2026-10-26 --tz-offset +08:00
.\timetrace-collector.exe export ".\merged.jsonl"
python tools/merge_report.py ".\merged.jsonl" --tz-offset +08:00 --json report.json
```

在 Python 命令后加 `--date 2026-10-26` 只统计指定日期，省略则汇总全部记录。时区默认固定 UTC+08:00，负偏移请写成 `--tz-offset=-05:00`。相同记录重复导入不会重复计时。坏行会被跳过并警告，请先检查警告再使用报告。报告包含设备和应用标识，请勿上传真实日志或报告。

## 从源码构建

### Windows · C++20

首次 CMake 配置需联网下载并校验 SQLite 与 nlohmann/json，离线源码路径和完整命令见 [存储指南](docs/06_STORAGE.md)。安装 Visual Studio 2022 的「使用 C++ 的桌面开发」工作负载、Windows SDK 和 CMake 3.20+。在仓库根目录执行以下命令。

```powershell
cmake -S apps/windows -B build/windows -G "Visual Studio 17 2022" -A x64
cmake --build build/windows --config Release --parallel
ctest --test-dir build/windows -C Release --output-on-failure --no-tests=error
.\build\windows\Release\timetrace-collector.exe
```

也可使用带 C++20 的 MinGW-w64 和 Ninja。改用独立目录配置 `cmake -S apps/windows -B build/mingw -G Ninja -DCMAKE_BUILD_TYPE=Release`，再运行 `cmake --build build/mingw` 和 `ctest --test-dir build/mingw --output-on-failure`。可执行程序直接位于 `build/mingw`。

### Android · Kotlin

安装 JDK 17、Android SDK Platform 35 和 Build Tools 35.0.0，配置 `ANDROID_HOME` 或 Android Studio 的 SDK 路径。仓库内含 Gradle 8.11.1 Wrapper，首次构建需联网下载依赖。

```powershell
cd apps/android
.\gradlew.bat --no-daemon :app:testDebugUnitTest :app:lintDebug :app:assembleDebug
```

### Python 测试

```powershell
python -m unittest discover -s tests -v
```

## 开发边界

当前版本使用 SQLite 做 Windows 本地存储、JSONL 做离线交换。Android 持久补采、Qt 界面和安全的局域网配对同步仍在 [产品需求](docs/01_PRD.md) 和 [架构草案](docs/02_ARCHITECTURE.md) 中规划。查看 [构建审查和真机测试清单](docs/05_BUILD_AUDIT.md) 了解自动检查的覆盖范围。

项目代码采用 [MIT](LICENSE) 许可。Gradle Wrapper 和脚本按 [Apache 2.0](apps/android/gradle/wrapper/LICENSE) 分发。欢迎按 [贡献指南](CONTRIBUTING.md) 提交合成测试用例，涉及隐私问题请参阅 [安全说明](SECURITY.md)。
