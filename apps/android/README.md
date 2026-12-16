# Android 采集器

Android 10（API 29）起可用。当前使用 Kotlin 和系统 Views，用户主动点击后读取最近 24 小时已结束的应用区间。无后台服务、网络权限或无障碍服务。

## 从源码构建

1. 安装 JDK 17 和 Android SDK。在 SDK Manager 中安装 **Android SDK Platform 35** 与 **Build Tools 35.0.0**，设置 `ANDROID_HOME` 指向 SDK。也可以用 Android Studio 打开本目录并设置 SDK 路径。
2. 在 `apps/android` 打开 PowerShell。首次构建需要从 Gradle、Google Maven 和 Maven Central 下载依赖。

```powershell
.\gradlew.bat --version
.\gradlew.bat --no-daemon :app:testDebugUnitTest :app:lintDebug :app:assembleDebug
```

Linux 和 macOS 使用 `./gradlew`。成功时生成 `app/build/outputs/apk/debug/app-debug.apk`，测试和 Lint 报告在 `app/build/reports/`。CI 同时用 SDK 的 `apksigner` 和 `aapt` 检查签名和 APK 权限。

项目固定 Android Gradle Plugin 8.9.2、Kotlin 2.1.20、Gradle 8.11.1。Wrapper 来自 [Gradle v8.11.1](https://github.com/gradle/gradle/tree/v8.11.1)，已包含脚本、JAR 和发行包校验值，免装全局 Gradle。[Gradle 官方校验值](https://gradle.org/release-checksums/) 可用于核对 JAR 和二进制发行包，许可见 [Apache 2.0](gradle/wrapper/LICENSE)。

## 在手机上试用

1. 安装自己构建的 APK，或从可信提交的 Actions 下载调试包。CI 的调试签名每次可能不同。换包前先导出旧数据，卸载会清除私有数据和随机安装标识。
2. 打开应用，点「打开使用情况访问设置」，在系统界面找到 TimeTrace 并手动授权。拒绝授权也能返回应用，不会自动读取。
3. 使用几个其他应用，切换回 TimeTrace，点「读取最近 24 小时」。页面列出已结束的区间数量与用时靠前的应用包名。
4. 点「导出上次快照为 JSONL」。在系统选择器选择保存位置。取消选择不会更改私有快照。要保持离线，请选手机本地目录。
5. 把文件传到电脑，用仓库的 [离线统计脚本](../../tools/merge_report.py) 读取。撤销系统授权后不能再读取新事件，旧快照仍可手动导出。

## 数据边界

- 仅声明 [PACKAGE_USAGE_STATS](https://developer.android.com/reference/android/Manifest.permission#PACKAGE_USAGE_STATS)。该权限由用户在设置中控制，清单只对此项标注 Lint 例外。代码读取前后都核验 AppOps，不能靠清单自动获得使用记录。
- 按 [UsageEvents](https://developer.android.com/reference/android/app/usage/UsageEvents.Event) 的时间顺序处理。切到其他应用、暂停、停止、锁屏或熄屏都会结束对应区间。不会把短暂换用另一个应用的时间补回原应用。关机后停止计时，重启时丢弃未闭合的旧活动。
- 仅保留最近一次成功读取的快照，成功读取空结果也会替换原快照。读取失败会保留上次完整快照。快照和随机安装标识在应用私有目录，系统备份规则排除这些文件。
- 时间窗起点的状态可能未知。未解锁、厂商裁剪、分屏、事件乱序或缺失、同类 Activity 实例切换会影响统计。查询结束仍在前台的应用不补结束时间。真机测试范围见 [检查清单](../../docs/05_BUILD_AUDIT.md)。
