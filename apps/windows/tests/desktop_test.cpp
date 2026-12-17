#include "ui/dashboard.h"

#include <QApplication>
#include <QComboBox>
#include <QDateEdit>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>

#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace timetrace;
using namespace timetrace::ui;

namespace {
void check(bool ok, const char* hint) {
    if (!ok) throw std::runtime_error(hint);
}

template<class Widget>
Widget* named(Dashboard& window, const QString& name) {
    auto* found = window.findChild<Widget*>(name);
    if (!found) throw std::runtime_error("Missing control " + utf8(name));
    return found;
}

QPushButton* visibleButton(Dashboard& window, const QString& name) {
    for (auto* button : window.findChildren<QPushButton*>()) {
        if (button->isVisible() && (button->text().trimmed() == name || button->accessibleName() == name))
            return button;
    }
    throw std::runtime_error("Missing button " + utf8(name));
}

void click(Dashboard& window, const QString& label) {
    auto* button = visibleButton(window, label);
    check(button->isEnabled(), "Button unavailable");
    QTest::mouseClick(button, Qt::LeftButton);
    QApplication::processEvents();
}

void finishFile(Dashboard& window) {
    check(QTest::qWaitFor([&]{ return !window.isBusy(); }, 12000), "File worker timeout");
}

void respondToDelete(Dashboard& window, bool approve) {
    bool sawQuestion = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!dialog) return;
        const auto wanted = approve ? QMessageBox::DestructiveRole : QMessageBox::RejectRole;
        for (auto* button : dialog->buttons()) {
            if (dialog->buttonRole(button) != wanted) continue;
            sawQuestion = dialog->defaultButton() && dialog->defaultButton()->text() == "取消" &&
                          dialog->informativeText().contains("demo-phone");
            button->click();
            return;
        }
        dialog->reject();
    });
    click(window, "删除记录");
    check(sawQuestion, "Deletion requires a confirmation naming the device, defaulting to cancel");
}

void snapshot(Dashboard& window, const QString& name) {
    QApplication::processEvents();
    QTest::qWait(30);
    const auto pixmap = window.grab();
    check(!pixmap.isNull() && pixmap.width() >= 920, "Window rendered");
    if (const auto folder = qEnvironmentVariable("TIMETRACE_TEST_IMAGES"); !folder.isEmpty()) {
        check(QDir().mkpath(folder), "Create temporary preview directory");
        check(pixmap.save(folder + "/" + name + ".png"), "Write UI preview");
    }
}

void run() {
    check(!QPixmap(":/controls/down.xpm").isNull(), "Resource for drop-down controls");
    QTemporaryDir dir;
    check(dir.isValid(), "Temporary directory");
    fs::path folder = dir.path().toStdWString();
    const auto db = folder / "timetrace.sqlite3";
    {
        Dashboard window(folder, true);
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.resize(1240, 850);
        window.show();
        snapshot(window, "overview");
        check(window.isDemo() && !window.isRecording() && !fs::exists(db), "Demo does not touch real storage");
        auto* date = named<QDateEdit>(window, "dateFilter");
        const auto today = date->date();
        click(window, "前一天");
        check(date->date() == today.addDays(-1), "Day navigation");
        click(window, "今天");
        check(date->date() == today, "Today shortcut");
        auto* week = named<QWidget>(window, "weekChart");
        QTest::mouseClick(week, Qt::LeftButton, Qt::NoModifier, QPoint(40, 30));
        check(date->date() == today.addDays(-6), "Click weekly bar to choose a day");
        click(window, "今天");
        QTest::mouseClick(named<QWidget>(window, "topApps"), Qt::LeftButton, Qt::NoModifier, QPoint(40, 12));
        auto* filter = named<QComboBox>(window, "appFilter");
        check(filter->isVisible() && filter->currentData() == "windows:Code.exe", "Application drill-down");
        click(window, "重置");
        click(window, "每日概览");
        auto* devices = named<QComboBox>(window, "deviceFilter");
        check(devices->count() == 3, "Two demo devices");
        devices->setCurrentIndex(2);
        click(window, "时间轴");
        auto* table = named<QTableWidget>(window, "records");
        check(table->rowCount() > 0, "Nonempty phone view");
        for (int i = 0; i < table->rowCount(); ++i)
            check(table->item(i, 3)->text() == "Android", "Device filter");
        devices->setCurrentIndex(0);
        snapshot(window, "timeline");
        auto* zoom = named<QComboBox>(window, "timelineZoom");
        zoom->setCurrentIndex(zoom->findData(3));
        check(visibleButton(window, "向后移动时间窗口")->isEnabled(), "Zoom into activity");
        click(window, "向后移动时间窗口");
        snapshot(window, "zoom");
        click(window, "向前移动时间窗口");
        const auto index = filter->findData("windows:Code.exe");
        check(index > 0, "Find app");
        filter->setCurrentIndex(index);
        check(table->rowCount() == 2, "App-specific timeline");
        click(window, "重置");
        check(table->rowCount() > 2 && zoom->currentData() == 24, "Reset filters");
        click(window, "应用统计");
        snapshot(window, "apps");
        auto* ranking = named<QTableWidget>(window, "ranking");
        auto* search = named<QLineEdit>(window, "appSearch");
        search->setText("CODE.EXE");
        check(ranking->rowCount() == 1 && ranking->item(0, 2)->text() == "windows:Code.exe", "App search");
        search->clear();
        click(window, "数据管理");
        check(!visibleButton(window, "选择 JSONL 文件")->isEnabled(), "Demo import disabled");
        check(!visibleButton(window, "删除记录")->isEnabled(), "Demo erase disabled");
        click(window, "每日概览");
        window.resize(980, 650);
        snapshot(window, "compact");
        window.resize(920, 530);
        snapshot(window, "small");
        const auto* exitDemo = visibleButton(window, "退出示例");
        check(window.rect().contains(exitDemo->mapTo(&window, exitDemo->rect().bottomRight())),
              "Recording control fits a short screen");
        window.resize(1240, 850);
        click(window, "退出示例");
        check(!window.isRecording() && fs::exists(db), "Real window starts paused");
        snapshot(window, "empty");
        check(!fs::exists(folder / "device_id.txt"), "No device creation without capture");
        click(window, "记录设置");
        auto* idle = named<QSpinBox>(window, "idleSeconds");
        auto* exclude = named<QPlainTextEdit>(window, "exclusions");
        idle->setValue(30);
        exclude->setPlainText("demo.exe\nDEMO.EXE\n不记录.exe");
        click(window, "保存设置");
        check(Store(db).preferences().exclusions.size() == 2, "Case insensitive exclusions");
        exclude->setPlainText("C:\\private\\not-allowed.exe");
        idle->setValue(60);
        click(window, "保存设置");
        check(Store(db).preferences().idle_seconds == 30, "Reject path, preserve preferences");
        window.close();
    }
    {
        Dashboard window(folder);
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.resize(1240, 850);
        window.show();
        click(window, "记录设置");
        check(named<QSpinBox>(window, "idleSeconds")->value() == 30, "Preferences after restart");
        snapshot(window, "settings");
        const auto file = folder / "demo.jsonl";
        const auto sample = demoRecords(QDate(2026, 10, 26), 480);
        export_records(file, sample, Format::jsonl);
        window.navigate(0);
        window.importPath(folder / "missing.jsonl");
        finishFile(window);
        check(Store(db).count() == 0 && named<QLabel>(window, "warning")->isVisible(), "Import failure reported");
        const auto after = forDay(QDate(2026, 11, 4), 480).begin;
        check(Store(db).insert({"more-recent", "demo-pc", "windows:Other.exe", after, after + 5000}) ==
              InsertResult::inserted, "Separate recent observation");
        window.importPath(file);
        finishFile(window);
        window.importPath(file);
        finishFile(window);
        check(Store(db).count() == static_cast<Millis>(sample.size()) + 1, "Repeated UI import");
        check(named<QDateEdit>(window, "dateFilter")->date() == QDate(2026, 10, 26), "Jump to file date, not database maximum");
        window.navigate(3);
        snapshot(window, "data");
        const auto target = folder / "export.jsonl";
        window.exportPath(target, Format::jsonl, false);
        finishFile(window);
        window.exportPath(folder / "all.csv", Format::csv, true);
        finishFile(window);
        check(fs::file_size(folder / "all.csv") > 100, "UI CSV export");
        Store another(folder / "backup.sqlite3");
        check(another.import_jsonl(target).inserted == 18, "Selected day export");
        window.exportPath(target, Format::jsonl, true);
        finishFile(window);
        check(named<QLabel>(window, "warning")->isVisible() && another.import_jsonl(target).duplicate == 18 &&
              another.count() == 18, "Export refuses to overwrite an existing backup");
        if (QApplication::platformName() == "offscreen") {
            auto* device = named<QComboBox>(window, "deleteTarget");
            device->setCurrentIndex(device->findData("demo-phone"));
            respondToDelete(window, false);
            check(Store(db).count("demo-phone") > 0, "Cancelling deletion leaves rows untouched");
            respondToDelete(window, true);
        } else {
            window.eraseDevice("demo-phone");
        }
        check(Store(db).devices() == std::vector<std::string>{"demo-pc"}, "Delete just the selected device");
        check(fs::exists(file) && fs::exists(target), "Exports retained");
        check(!window.isRecording(), "No implicit collection");
        window.close();
    }
    {
        // Use the same timer, exclusion rules, checkpoint path and pause button
        // as a real session. No call to Windows foreground APIs in this test.
        const auto trial = folder / L"模拟记录";
        int polls = 0;
        Dashboard window(trial, false, [&](Capture& session) {
            ++polls;
            const auto now = utc_ms();
            session.sample(now - 3000, "windows:Private.EXE");
            session.sample(now - 2000, "windows:Example.exe");
            session.sample(now - 1000, "windows:Example.exe");
        });
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.show();
        click(window, "记录设置");
        named<QPlainTextEdit>(window, "exclusions")->setPlainText("private.exe");
        {
            CollectorLock independent;
            click(window, "保存设置");
            check(Store(trial / "timetrace.sqlite3").preferences().exclusions.empty(),
                  "Cannot silently change exclusions under an independent collector");
        }
        click(window, "保存设置");
        check(!window.isRecording() && !polls, "Opening and saving preferences does not observe foreground apps");
        click(window, "开始记录");
        check(window.isRecording() && polls == 1, "Recording starts on click");
        click(window, "数据管理");
        check(!visibleButton(window, "暂停记录后可导入")->isEnabled(), "Import disabled during recording");
        click(window, "暂停记录");
        Store local(trial / "timetrace.sqlite3");
        const auto stored = local.query();
        check(!window.isRecording() && stored.size() == 1 && stored.front().app_id == "windows:Example.exe",
              "Paused session flushed without excluded application");
        click(window, "继续记录");
        check(polls == 2 && window.isRecording(), "Resume requires an explicit action");
        window.exportPath(trial / "copy.jsonl", Format::jsonl, true);
        check(window.isBusy(), "Export is asynchronous");
        visibleButton(window, "暂停记录")->click();
        check(!window.isRecording(), "Pause remains immediate during export");
        finishFile(window);
        check(fs::exists(trial / "copy.jsonl"), "Export completed after pause");
        click(window, "继续记录");
        window.close();
        check(!window.isRecording() && polls == 3, "Closing stops capture by default");
    }
    {
        const auto lanes = folder / "lanes";
        Store dbWithLanes(lanes / "timetrace.sqlite3");
        const auto date = QDate(2026, 11, 3);
        const auto t = forDay(date, 480).begin;
        const std::vector<Record> mixed = {
            {"a", "pc", "windows:A.exe", t, t + 30000},
            {"b", "phone", "android:b", t + 5000, t + 15000, "android_usage_events", "estimated"},
            {"c", "pc", "windows:A.exe", t + 30000, t + 60000},
            {"d", "pc", "windows:A.exe", t + 61000, t + 70000},
        };
        for (const auto& row : mixed) check(dbWithLanes.insert(row) == InsertResult::inserted, "Seed lanes");
        Dashboard window(lanes);
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.show();
        window.setDay(date);
        click(window, "时间轴");
        auto* table = named<QTableWidget>(window, "records");
        check(table->rowCount() == 3 && table->item(0, 1)->text() == "00:01:00" &&
              table->item(1, 2)->text().contains("估算"), "Merge per device, keep gaps and mark estimates");
        window.close();
    }
    {
        const auto pending = folder / "pending-only";
        Store dbWithCheckpoint(pending / "timetrace.sqlite3");
        dbWithCheckpoint.checkpoint({"incomplete", "test-device", "windows:Test.exe", 100, 5100});
        Dashboard window(pending);
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.show();
        click(window, "数据管理");
        auto* device = named<QComboBox>(window, "deleteTarget");
        check(device->findData("test-device") > 0 && device->itemText(1).contains("未结束"),
              "Pending device can be found before a new session");
        window.eraseDevice("test-device");
        check(!dbWithCheckpoint.has_checkpoint() && !window.isRecording() && !fs::exists(pending / "device_id.txt"),
              "Deleting a checkpoint does not record new activity");
    }
}
} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QLocale::setDefault(QLocale(QLocale::Chinese, QLocale::China));
    installStyle();
    try {
        run();
        std::cout << "Dashboard pages, navigation, filters, storage and privacy checks passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
