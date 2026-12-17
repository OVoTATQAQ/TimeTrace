#include "dashboard.h"
#include "widgets.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QMenu>
#include <QMessageBox>
#include <QScrollBar>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QStyle>

#include <algorithm>
#include <numeric>

namespace timetrace::ui {
namespace {
QString metricText(Millis ms, bool primary, bool empty) {
    const auto main = primary ? "#0F6A60" : "#173644";
    const auto emphasis = [main](const QString& number) {
        return QString("<span style='font-family:Segoe UI;color:%1;font-size:31px;font-weight:700'>%2</span>")
            .arg(main, number);
    };
    const auto unit = [](const QString& value) {
        return QString("<span style='color:#52707A;font-size:13px'> %1 </span>").arg(value);
    };
    if (empty) return emphasis("—");
    if (ms > 0 && ms < 1000) return emphasis("&lt;1") + unit("秒");
    if (ms > 0 && ms < 60000) return emphasis(QString::number(ms / 1000)) + unit("秒");
    QString value;
    if (ms >= 3600000) value += emphasis(QString::number(ms / 3600000)) + unit("小时");
    return value + emphasis(QString::number(ms / 60000 % 60)) + unit("分钟");
}

bool inRange(const Record& row, const Query& q) {
    return row.start_ms < q.end && row.end_ms > q.begin &&
        (q.device.empty() || row.device_id == q.device) && (q.app.empty() || row.app_id == q.app);
}
} // namespace

Dashboard::Dashboard(const fs::path& folder, bool demo, Poll poll) : folder_(folder), poll_(std::move(poll)) {
    makeTray();
    buildWindow();
    sampleTimer_.setInterval(1000);
    sampleTimer_.setTimerType(Qt::PreciseTimer);
    connect(&sampleTimer_, &QTimer::timeout, this, [this] {
        if (!capture_) return;
        try {
            poll_(*capture_);
        } catch (const std::exception& e) {
            sampleTimer_.stop();
            capture_.reset();
            updateStatus();
            fail(e);
        }
    });
    refreshTimer_.setInterval(5000);
    connect(&refreshTimer_, &QTimer::timeout, this, [this] {
        if (!initialized_ || busy_ || QApplication::activePopupWidget()) return;
        guarded([this] {
            const auto current = today();
            const bool midnight = current != today_;
            const bool follow = date_->date() == today_;
            today_ = current;
            if (midnight && demo_) {
                demoAnchor_ = current;
                demoRows_ = demoRecords(current, preferences_.offset_minutes);
            }
            if (midnight && follow) setDay(current);
            else if (isVisible() && (capture_ || midnight) && stack_->currentIndex() < 4) refresh();
        });
    });
    notificationTimer_.setSingleShot(true);
    connect(&notificationTimer_, &QTimer::timeout, notice_, &QLabel::hide);
    setDemo(demo);
    refreshTimer_.start();
}

Dashboard::~Dashboard() = default;

QDate Dashboard::today() const {
    return QDateTime::currentDateTimeUtc().addSecs(preferences_.offset_minutes * 60).date();
}

void Dashboard::makeTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;
    tray_ = new QSystemTrayIcon(brandIcon(), this);
    auto* menu = new QMenu(this);
    auto restore = [this] { showNormal(); raise(); activateWindow(); };
    menu->addAction("打开 TimeTrace", this, restore);
    trayRecord_ = menu->addAction("开始记录", this, [this] {
        guarded([this]{ setRecording(!capture_); });
    });
    menu->addSeparator();
    menu->addAction("退出并停止记录", this, [this] {
        hideOnClose_->setChecked(false);
        close();
    });
    tray_->setContextMenu(menu);
    connect(tray_, &QSystemTrayIcon::activated, this, [restore](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) restore();
    });
}

void Dashboard::closeEvent(QCloseEvent* event) {
    if (tray_ && QSystemTrayIcon::isSystemTrayAvailable() && hideOnClose_->isChecked() && !demo_) {
        tray_->show();
        hide();
        event->ignore();
        return;
    }
    try {
        if (capture_) setRecording(false);
    } catch (const std::exception& error) {
        fail(error);
        if (!isVisible()) showNormal();
        event->ignore();
        return;
    }
    if (busy_) {
        showNotice("正在处理文件，完成后即可退出。");
        if (!isVisible()) showNormal();
        event->ignore();
        return;
    }
    if (tray_) tray_->hide();
    event->accept();
}

void Dashboard::setDemo(bool enabled) {
    if (busy_ || capture_) return;
    if (enabled) {
        preferences_ = Preferences{};
        demoAnchor_ = today();
        demoRows_ = demoRecords(demoAnchor_, preferences_.offset_minutes);
    } else {
        if (!store_) store_ = std::make_unique<Store>(folder_ / L"timetrace.sqlite3");
        preferences_ = store_->preferences();
        demoRows_.clear();
    }
    demo_ = enabled;
    initialized_ = true;
    notice_->hide();
    today_ = today();
    {
        QScopedValueRollback<bool> guard(updating_, true);
        devices_->clear();
        date_->setDate(today_);
        timelineFilter_->clear();
        search_->clear();
        zoom_->setCurrentIndex(0);
        hideOnClose_->setChecked(false);
    }
    refreshSettings();
    updateStatus();
    navigate(0);
    if (!demo_ && store_->has_checkpoint())
        showNotice("本机有未结束的记录。如果上次记录意外中断，下次开始时会恢复至最后一次保存的时间。");
}

void Dashboard::setDay(QDate value) {
    if (!value.isValid() || value < date_->minimumDate() || value > date_->maximumDate()) return;
    const QSignalBlocker block(date_);
    date_->setDate(value);
    guarded([this]{ refresh(); });
}

void Dashboard::navigate(int index) {
    if (index < 0 || index >= stack_->count()) return;
    static const QStringList titles = {"每日概览", "时间轴", "应用统计", "数据管理", "记录设置"};
    navigation_->button(index)->setChecked(true);
    stack_->setCurrentIndex(index);
    for (int i = 0; i < stack_->count(); ++i) {
        auto* view = stack_->widget(i);
        view->setSizePolicy(i == index ? QSizePolicy::Preferred : QSizePolicy::Ignored,
                            i == index ? QSizePolicy::Preferred : QSizePolicy::Ignored);
    }
    heading_->setText(titles[index]);
    filters_->setVisible(index < 4);
    scroll_->verticalScrollBar()->setValue(0);
    guarded([this]{ refresh(); });
}

void Dashboard::guarded(const std::function<void()>& operation) {
    try { operation(); }
    catch (const CollectorBusy&) { showNotice("另一份 TimeTrace 正在记录。请先暂停它，再重试此操作。", true); }
    catch (const std::exception& error) { fail(error); }
}

void Dashboard::fail(const std::exception& error) {
    showNotice("操作未完成 · " + QString::fromUtf8(error.what()), true);
    if (tray_ && !isVisible()) tray_->showMessage("TimeTrace", "操作未完成，请打开窗口查看。");
}

void Dashboard::showNotice(const QString& message, bool warning) {
    notice_->setObjectName(warning ? "warning" : "tip");
    notice_->style()->unpolish(notice_);
    notice_->style()->polish(notice_);
    notice_->setText(message);
    notice_->show();
    notificationTimer_.start(warning ? 16000 : 6500);
}

void Dashboard::setRecording(bool on) {
    if (demo_ || (on && busy_) || on == static_cast<bool>(capture_)) return;
    if (on) {
        auto session = std::make_unique<Capture>(*store_, folder_);
        const auto migrated = store_->migrate_legacy(folder_ / L"segments.jsonl");
        poll_(*session);
        const bool recovered = session->recovered();
        capture_ = std::move(session);
        sampleTimer_.start();
        resumedBefore_ = true;
        if (migrated) reportImport(*migrated, true);
        else if (recovered) showNotice("上次记录中断，已恢复至最后一次保存的时间。");
        else showNotice("已开始本机记录。可随时暂停或设置排除应用。");
        if (!devices_->currentData().toString().isEmpty()) {
            const QSignalBlocker block(devices_);
            devices_->setCurrentIndex(0);
        }
        setDay(today());
    } else {
        sampleTimer_.stop();
        auto session = std::move(capture_);
        try { session->pause(); }
        catch (...) { updateStatus(); throw; }
        showNotice("已暂停记录。历史数据仍可查看和导出。");
    }
    updateStatus();
    refresh();
}

void Dashboard::updateStatus() {
    const bool recording = isRecording();
    const auto color = demo_ ? "#D59350" : recording ? "#169B7A" : "#95A6B0";
    statusDot_->setStyleSheet(QString("background:%1;border-radius:4px;").arg(color));
    status_->setText(demo_ ? "示例模式" : recording ? "正在记录" : resumedBefore_ ? "记录已暂停" : "记录未开启");
    const auto title = demo_ ? "退出示例" : recording ? "暂停记录" : resumedBefore_ ? "继续记录" : "开始记录";
    toggle_->setText(title);
    toggle_->setAccessibleName(title);
    toggle_->setIcon(glyph(demo_ ? "left" : recording ? "pause" : "play", Qt::white, 17));
    toggle_->setEnabled(recording || !busy_);
    demoSwitch_->setVisible(!demo_);
    demoSwitch_->setEnabled(!recording && !busy_);
    demoSwitch_->setToolTip(recording ? "请先暂停记录，再浏览示例" : "示例不会写入数据库");
    zoneLabel_->setText((demo_ ? "仅供预览  ·  " : "本地存储  ·  ") + offsetLabel(preferences_.offset_minutes));
    setWindowTitle(demo_ ? "TimeTrace · 示例数据" : recording ? "TimeTrace · 正在记录" : "TimeTrace");
    if (tray_) {
        trayRecord_->setText(title);
        trayRecord_->setEnabled(!demo_ && (recording || !busy_));
        tray_->setToolTip("TimeTrace · " + status_->text());
        tray_->setVisible(!testAttribute(Qt::WA_DontShowOnScreen) && !demo_ && (recording || hideOnClose_->isChecked()));
    }
    saveSettings_->setEnabled(!demo_ && !busy_);
    idle_->setEnabled(!demo_ && !busy_);
    zone_->setEnabled(!demo_ && !busy_);
    exclusions_->setEnabled(!demo_ && !busy_);
    hideOnClose_->setEnabled(tray_ && !demo_);
    importButton_->setEnabled(!demo_ && !busy_ && !recording);
    exportButton_->setEnabled(!demo_ && !busy_);
    deleteTarget_->setEnabled(!demo_ && !recording && !busy_);
    deleteButton_->setEnabled(!demo_ && !recording && !busy_ && deleteTarget_->currentIndex() > 0);
    deleteButton_->setToolTip(recording ? "请先暂停采集" : "请先选择一台设备");
}

std::vector<Record> Dashboard::rows(const Query& q, bool includeLive) const {
    std::vector<Record> result;
    if (demo_) {
        for (const auto& record : demoRows_) if (inRange(record, q)) result.push_back(record);
    } else {
        result = store_->query(q);
        if (includeLive && capture_) {
            const auto open = capture_->active();
            if (open && inRange(*open, q)) {
                const auto position = std::upper_bound(result.begin(), result.end(), open->start_ms,
                    [](Millis at, const Record& row){ return at < row.start_ms; });
                result.insert(position, *open);
            }
        }
    }
    return result;
}

void Dashboard::syncFilters() {
    const auto wanted = devices_->currentData().toString();
    auto ids = demo_ ? std::vector<std::string>{"demo-pc", "demo-phone"} : store_->devices();
    if (capture_ && std::find(ids.begin(), ids.end(), capture_->device()) == ids.end())
        ids.push_back(capture_->device());
    devices_->clear();
    comboItem(devices_, "全部设备", "");
    for (const auto& id : ids) {
        const bool android = demo_ ? id == "demo-phone" : store_->is_android(id);
        comboItem(devices_, deviceName(id, android), text(id));
    }
    devices_->setCurrentIndex(std::max(0, devices_->findData(wanted)));
    const QDate selected = date_->date();
    day_ = forDay(selected, preferences_.offset_minutes);
    day_.device = utf8(devices_->currentData().toString());
    daily_ = rows(day_);
    stats_ = summarize(daily_, day_);
    todayButton_->setEnabled(selected != today_);
    nextDay_->setEnabled(selected < date_->maximumDate());
    previousDay_->setEnabled(selected > date_->minimumDate());
    const QString mode = demo_ ? "示例数据  ·  " : "";
    const auto weekDay = QLocale(QLocale::Chinese, QLocale::China).toString(selected, "dddd");
    if (stack_->currentIndex() < 3)
        subtitle_->setText(mode + selected.toString("M 月 d 日") + "  " + weekDay);
    else if (stack_->currentIndex() == 3)
        subtitle_->setText(demo_ ? "示例模式不读写本机数据" : "本机文件与跨设备导入");
    else subtitle_->setText(demo_ ? "退出示例后可修改本机偏好" : "自定义采集规则和显示方式");
}

void Dashboard::refresh() {
    if (!initialized_ || updating_) return;
    QScopedValueRollback<bool> guard(updating_, true);
    syncFilters();
    switch (stack_->currentIndex()) {
        case 0: refreshOverview(); break;
        case 1: refreshTimeline(); break;
        case 2: refreshApps(); break;
        case 3: refreshData(); break;
        default: break;
    }
    stack_->setMinimumHeight(stack_->currentWidget()->minimumSizeHint().height());
    stack_->updateGeometry();
}

void Dashboard::refreshOverview() {
    const bool noData = !demo_ && !capture_ && devices_->count() == 1;
    intro_->setVisible(noData);
    intro_->setEnabled(!busy_);
    overviewBody_->setVisible(!noData);
    filters_->setVisible(!noData);
    if (noData) {
        subtitle_->setText("还没有本机记录");
        return;
    }
    const std::array<Millis, 3> values = {stats_.unique_ms, stats_.device_total_ms, stats_.overlap_ms()};
    for (int i = 0; i < 3; ++i) {
        metrics_[i]->setText(metricText(values[i], i == 0, daily_.empty()));
        metrics_[i]->setToolTip(daily_.empty() ? "没有观测记录" : duration(values[i], true));
    }
    overviewTimeline_->setData(daily_, day_);
    top_->setData(stats_);
    std::array<Millis, 2> platform{};
    std::set<std::string> counted;
    for (const auto& record : daily_) {
        if (counted.insert(record.device_id).second)
            platform[record.source == "android_usage_events"] += stats_.per_device_ms.at(record.device_id);
    }
    for (int i = 0; i < 2; ++i) {
        deviceTotals_[i]->setVisible(platform[i] > 0);
        deviceTotals_[i]->setText(QString(i ? "Android   " : "Windows   ") + duration(platform[i]));
    }
    infoPanel_->setVisible(!daily_.empty());
    Query range = day_;
    range.begin -= 6 * 86400000LL;
    const auto week = rows(range);
    std::array<Millis, 7> days{};
    for (int i = 0; i < 7; ++i) {
        Query date = day_;
        date.begin -= (6 - i) * 86400000LL;
        date.end = date.begin + 86400000LL;
        days[i] = summarize(week, date).unique_ms;
    }
    week_->setData(date_->date(), days);
    const auto sum = std::accumulate(days.begin(), days.end(), Millis{0});
    weekTotal_->setText(sum ? "合计 " + compact(sum) : "");
}

void Dashboard::refreshTimeline() {
    const auto previous = timelineFilter_->currentData().toString();
    {
        QSignalBlocker block(timelineFilter_);
        timelineFilter_->clear();
        comboItem(timelineFilter_, "全部应用", "");
        for (const auto& [id, time] : stats_.per_app_ms) {
            Q_UNUSED(time);
            comboItem(timelineFilter_, appName(id), text(id));
        }
        timelineFilter_->setCurrentIndex(std::max(0, timelineFilter_->findData(previous)));
    }
    const auto filter = utf8(timelineFilter_->currentData().toString());
    std::vector<Record> visible;
    std::map<std::string, std::size_t> lastOnDevice;
    for (const auto& record : daily_) {
        if (!filter.empty() && record.app_id != filter) continue;
        auto part = record;
        part.start_ms = std::max(record.start_ms, day_.begin);
        part.end_ms = std::min(record.end_ms, day_.end);
        // Android observations can sort between two periodic Windows commits.
        // Merge adjacent intervals within a lane, never across a real gap.
        if (const auto it = lastOnDevice.find(part.device_id); it != lastOnDevice.end()) {
            auto& previous = visible[it->second];
            if (previous.app_id == part.app_id && previous.end_ms >= part.start_ms &&
                previous.source == part.source && previous.confidence == part.confidence) {
                previous.end_ms = std::max(previous.end_ms, part.end_ms);
                continue;
            }
        }
        lastOnDevice[part.device_id] = visible.size();
        visible.push_back(std::move(part));
    }
    detailsTimeline_->setData(visible, day_);
    setRecords(visible);
}

void Dashboard::setRecords(const std::vector<Record>& rows) {
    const int oldScroll = records_->verticalScrollBar()->value();
    records_->setUpdatesEnabled(false);
    records_->setRowCount(static_cast<int>(rows.size()));
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const auto& record = rows[i];
        item(records_, i, 0, clockLabel(record.start_ms, day_.begin));
        records_->item(i, 0)->setData(Qt::UserRole, static_cast<qlonglong>(record.start_ms));
        records_->item(i, 0)->setData(Qt::UserRole + 1, static_cast<qlonglong>(record.end_ms));
        item(records_, i, 1, clockLabel(record.end_ms, day_.begin));
        auto displayName = appName(record.app_id);
        if (record.confidence == "estimated") displayName += "  ·  估算";
        item(records_, i, 2, displayName, text(record.app_id), appColor(record.app_id).darker(113));
        item(records_, i, 3, deviceName(record.device_id, record.source == "android_usage_events"), text(record.device_id));
        item(records_, i, 4, duration(record.end_ms - record.start_ms, true));
    }
    records_->setUpdatesEnabled(true);
    records_->verticalScrollBar()->setValue(oldScroll);
    recordCount_->setText(rows.empty() ? "暂无记录" : QString("%1 段").arg(rows.size()));
}

void Dashboard::showApp(const std::string& app, Millis at) {
    navigate(1);
    const auto index = timelineFilter_->findData(text(app));
    if (index >= 0) timelineFilter_->setCurrentIndex(index);
    records_->clearSelection();
    for (int r = 0; r < records_->rowCount(); ++r) {
        auto* cell = records_->item(r, 0);
        const auto start = cell->data(Qt::UserRole).toLongLong(), end = cell->data(Qt::UserRole + 1).toLongLong();
        if (at < 0 || (start <= std::max(at, day_.begin) && at < end)) {
            records_->selectRow(r);
            records_->scrollToItem(cell);
            detailsTimeline_->reveal(at < 0 ? start : at);
            break;
        }
    }
}

void Dashboard::refreshApps() {
    std::vector<std::pair<std::string, Millis>> sorted(stats_.per_app_ms.begin(), stats_.per_app_ms.end());
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    const auto needle = search_->text().trimmed();
    const int oldScroll = ranking_->verticalScrollBar()->value();
    ranking_->setUpdatesEnabled(false);
    ranking_->setRowCount(static_cast<int>(sorted.size()));
    int count = 0, rank = 0;
    for (const auto& [id, value] : sorted) {
        ++rank;
        if (!needle.isEmpty() && !text(id).contains(needle, Qt::CaseInsensitive) &&
            !appName(id).contains(needle, Qt::CaseInsensitive)) continue;
        item(ranking_, count, 0, QString::number(rank));
        item(ranking_, count, 1, appName(id), text(id), appColor(id).darker(118));
        item(ranking_, count, 2, text(id));
        item(ranking_, count, 3, duration(value, true));
        item(ranking_, count, 4, QString::number(100.0 * value / stats_.unique_ms, 'f', 1) + "%");
        ++count;
    }
    ranking_->setRowCount(count);
    ranking_->setUpdatesEnabled(true);
    ranking_->verticalScrollBar()->setValue(oldScroll);
    appCount_->setText(count ? QString("%1 个应用").arg(count) : "无匹配记录");
}

} // namespace timetrace::ui
