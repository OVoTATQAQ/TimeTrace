# TimeTrace

把 Windows 与 Android 的应用使用记录放在同一条时间轴上。Windows 桌面版用 SQLite 本地保存，Android 手动导出 JSONL。两台设备同时使用时，可以分别看设备累计和去重后的用时。

**v0.1.0-dev · 开发预览**　[桌面版指南](docs/07_DESKTOP.md) · [构建记录](https://github.com/OVoTATQAQ/TimeTrace/actions/workflows/test.yml) · [隐私说明](PRIVACY.md) · [验证清单](docs/05_BUILD_AUDIT.md) · [Windows 数据库与查询](docs/06_STORAGE.md) · [开发路线图](docs/03_ROADMAP.md)

解压 **TimeTrace-Desktop-Windows-x64**，双击 **TimeTrace.exe**，点 **先看示例**。也可以直接双击 **Start-Demo.cmd** 预览虚构的一周。桌面版每次启动默认暂停，点击 **开始记录** 才会采集。

![桌面版每日概览，展示虚构的 Windows、Android 时间轴和七天趋势](docs/images/desktop-demo.png)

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
| `TimeTrace-Desktop-Windows-x64` | Windows 10/11 x64 中文桌面版，含运行库、示例、校验值和使用指南 |
| `TimeTrace-Windows-x64` | Windows 10/11 x64 控制台程序 `timetrace-collector.exe`，没有安装或自启动步骤 |
| `TimeTrace-Android-debug` | Android 10+ 调试包 `app-debug.apk`，仅供测试 |
| `Android-reports` | JVM 单元测试和 Android Lint 报告 |
| `TimeTrace-QtBase-source-6.8.3` | 与桌面版动态库对应的 Qt Base 源码，运行时无需下载 |

Windows 程序未做代码签名。APK 使用临时调试证书签名，不同构建可能无法直接覆盖安装。**卸载应用前先导出需要保留的快照。** 没有正式安装包、云账号或自动跨设备同步。

### Windows 桌面版

点 **每日概览** 可切换日期、设备或点击周趋势。点时间段可筛选应用，**时间轴** 支持缩放和平移，**应用统计** 支持搜索文件名和包名。在 **记录设置** 中设置空闲阈值、排除应用和显示时区。默认关闭窗口就停止，只有手动勾选才会在本次运行中保留到托盘。

退出示例并暂停记录后，进入 **数据管理 → 选择 JSONL 文件** 导入手机快照。可导出当前日期和设备或全部历史，按设备删除须确认。详见 [桌面版使用指南](docs/07_DESKTOP.md)。

### Windows 控制台版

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

以下是独立控制台版的构建步骤。构建图形界面请启用 `-DTIMETRACE_DESKTOP=ON`，参考 [Qt 依赖、构建与便携打包](docs/07_DESKTOP.md#从源码构建)。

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

当前桌面版通过 JSONL 做离线交换。Android 持久补采和局域网配对同步仍在 [产品需求](docs/01_PRD.md) 和 [架构草案](docs/02_ARCHITECTURE.md) 中规划。查看 [构建审查和真机测试清单](docs/05_BUILD_AUDIT.md) 了解自动检查的覆盖范围。Qt 和其他组件保留各自的许可，见 [第三方声明](apps/windows/THIRD_PARTY.md)。

项目代码采用 [MIT](LICENSE) 许可。Gradle Wrapper 和脚本按 [Apache 2.0](apps/android/gradle/wrapper/LICENSE) 分发。欢迎按 [贡献指南](CONTRIBUTING.md) 提交合成测试用例，涉及隐私问题请参阅 [安全说明](SECURITY.md)。
