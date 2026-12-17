#include "dashboard.h"
#include "widgets.h"

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMessageBox>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimeZone>
#include <QtConcurrent/QtConcurrentRun>

#include <stdexcept>

namespace timetrace::ui {
namespace {
QString localPath(const fs::path& file) {
    return QDir::toNativeSeparators(QString::fromStdWString(file.wstring()));
}

QString documentsFolder() {
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

struct FileResult {
    ImportResult imported;
    QString error;
    std::size_t count = 0;
};

template<class Work, class Done>
void runFileTask(QWidget* parent, Work work, Done done) {
    auto* watcher = new QFutureWatcher<FileResult>(parent);
    QObject::connect(watcher, &QFutureWatcher<FileResult>::finished, parent, [watcher, done] {
        const auto result = watcher->result();
        watcher->deleteLater();
        done(result);
    });
    watcher->setFuture(QtConcurrent::run([work] {
        FileResult result;
        try { work(result); }
        catch (const std::exception& e) { result.error = QString::fromUtf8(e.what()); }
        return result;
    }));
}
} // namespace

void Dashboard::refreshData() {
    const auto previous = deleteTarget_->currentData();
    deleteTarget_->clear();
    comboItem(deleteTarget_, "选择一台设备", "");
    if (demo_) {
        dbDetails_->setText("退出示例后可导入、导出或删除本机记录。");
        dbPath_->setText("示例记录只存在于内存中。");
    } else {
        const auto db = localPath(folder_ / L"timetrace.sqlite3");
        const auto bytes = QFileInfo(db).size() + QFileInfo(db + "-wal").size() + QFileInfo(db + "-shm").size();
        const auto ids = store_->devices();
        dbDetails_->setText(QString("%1 台设备    ·    %2 条已保存记录    ·    %3")
            .arg(ids.size()).arg(store_->count()).arg(QLocale().formattedDataSize(bytes)));
        dbPath_->setText(db);
        for (const auto& id : ids) {
            const auto name = deviceName(id, store_->is_android(id));
            const auto summary = QString("   ·   %1 条").arg(store_->count(id));
            comboItem(deleteTarget_, name + summary + (store_->has_checkpoint(id) ? " + 未结束记录" : ""), text(id));
        }
        deleteTarget_->setCurrentIndex(std::max(0, deleteTarget_->findData(previous)));
    }
    exportScope_->setItemText(0, date_->date().toString("yyyy-MM-dd") + "  ·  " + devices_->currentText());
    updateStatus();
    importButton_->setEnabled(!demo_ && !busy_ && !capture_);
    importButton_->setText(capture_ ? "暂停记录后可导入" : "选择 JSONL 文件");
    deleteButton_->setText(capture_ ? "请先暂停记录" : "删除记录");
}

void Dashboard::refreshSettings() {
    idle_->setValue(preferences_.idle_seconds);
    auto index = zone_->findData(preferences_.offset_minutes);
    if (index < 0) {
        zone_->addItem(offsetLabel(preferences_.offset_minutes), preferences_.offset_minutes);
        index = zone_->count() - 1;
    }
    zone_->setCurrentIndex(index);
    QStringList filenames;
    for (const auto& rule : preferences_.exclusions) filenames.append(text(rule).mid(8));
    exclusions_->setPlainText(filenames.join('\n'));
}

void Dashboard::saveSettings() {
    if (demo_ || busy_) return;
    guarded([this] {
        auto next = preferences_;
        next.idle_seconds = idle_->value();
        next.offset_minutes = zone_->currentData().toInt();
        next.exclusions.clear();
        for (auto file : exclusions_->toPlainText().split('\n')) {
            file = file.trimmed();
            if (file.isEmpty()) continue;
            if (file.startsWith("windows:", Qt::CaseInsensitive)) file.remove(0, 8);
            if (file.size() > 255 || file.size() <= 4 || !file.endsWith(".exe", Qt::CaseInsensitive) ||
                file.contains(QRegularExpression(R"([\/\\:*?"<>|\x00-\x1f])"))) {
                showNotice("请每行填写一个 .exe 文件名，不要包含文件夹路径或通配符。", true);
                return;
            }
            const auto name = utf8("windows:" + file);
            if (!excluded(name, next)) next.exclusions.insert(name);
        }
        const bool follow = date_->date() == today_;
        // An independent collector cannot apply these changes to its running
        // session. Do not claim an exclusion is active while it is still polling.
        std::optional<CollectorLock> onlyWriter;
        if (!capture_) onlyWriter.emplace();
        store_->set_preferences(next);
        preferences_ = next;
        if (capture_) {
            try { capture_->apply(next); }
            catch (...) {
                sampleTimer_.stop();
                capture_.reset();
                updateStatus();
                throw;
            }
        }
        today_ = today();
        refreshSettings();
        if (follow) setDay(today_);
        updateStatus();
        refresh();
        showNotice("已保存本机设置。排除列表只影响从现在开始的采集。");
    });
}

void Dashboard::setBusy(bool busy) {
    busy_ = busy;
    intro_->setEnabled(!busy);
    updateStatus();
    if (busy_) {
        showNotice("正在本机处理文件…");
        notificationTimer_.stop();
    }
}

void Dashboard::reportImport(const ImportResult& result, bool legacy) {
    auto message = QString("%1  ·  新增 %2 条，重复 %3 条")
        .arg(legacy ? "旧日志已迁移" : "导入完成").arg(result.inserted).arg(result.duplicate);
    const bool warning = result.invalid || result.conflicts;
    if (warning) {
        QStringList lines;
        for (auto line : result.problem_lines) lines.append(QString::number(line));
        message += QString("，无效 %1 条，冲突 %2 条。请检查第 %3 行（最多列出 10 行）。")
            .arg(result.invalid).arg(result.conflicts).arg(lines.join("、"));
    }
    showNotice(message, warning);
}

void Dashboard::finishImport(const ImportResult& result) {
    const auto latest = result.latest_end;
    if (result.inserted + result.duplicate > 0 && latest > 0) {
        const auto recent = QDateTime::fromMSecsSinceEpoch(latest - 1, QTimeZone::UTC)
                            .addSecs(preferences_.offset_minutes * 60).date();
        const QSignalBlocker block(devices_);
        devices_->setCurrentIndex(0);
        if (recent.isValid() && recent.year() <= 9999) setDay(recent);
    }
    refresh();
    reportImport(result);
}

void Dashboard::importPath(const fs::path& path) {
    if (demo_ || busy_ || capture_) throw std::runtime_error("Pause recording and exit demo mode before importing");
    const auto db = folder_ / L"timetrace.sqlite3";
    setBusy(true);
    runFileTask(this, [file = path, db](FileResult& result) {
        Store worker(db);
        result.imported = worker.import_jsonl(file);
    }, [this](const FileResult& result) {
        setBusy(false);
        if (!result.error.isEmpty()) { showNotice("导入未完成 · " + result.error, true); return; }
        guarded([&]{ finishImport(result.imported); });
    });
}

void Dashboard::startImport() {
    if (demo_ || busy_ || capture_) return;
    const auto path = QFileDialog::getOpenFileName(this, "选择使用记录", documentsFolder(),
                                                  "TimeTrace 记录 (*.jsonl *.ndjson);;所有文件 (*)");
    if (!path.isEmpty()) guarded([&]{ importPath(fs::path(path.toStdWString())); });
}

void Dashboard::startExport() {
    if (demo_ || busy_) return;
    const bool all = exportScope_->currentIndex() == 1;
    const bool csv = format_->currentIndex() == 1;
    const auto extension = csv ? ".csv" : ".jsonl";
    QString name = "TimeTrace-" + (all ? QString("all") : date_->date().toString("yyyy-MM-dd")) +
        "-" + QTime::currentTime().toString("HHmmss") + extension;
    auto path = QFileDialog::getSaveFileName(this, "导出到新文件", QDir(documentsFolder()).filePath(name),
        csv ? "表格文件 (*.csv)" : "TimeTrace 记录 (*.jsonl)", nullptr, QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty()) return;
    if (!path.endsWith(extension, Qt::CaseInsensitive)) path += extension;
    if (QFileInfo::exists(path)) { showNotice("该文件已存在，请选择一个新文件名。", true); return; }
    guarded([&]{ exportPath(fs::path(path.toStdWString()), csv ? Format::csv : Format::jsonl, all); });
}

void Dashboard::exportPath(const fs::path& path, Format format, bool all) {
    if (demo_ || busy_) throw std::runtime_error("Exit demo mode before exporting");
    const auto q = all ? Query{} : day_;
    const auto db = folder_ / L"timetrace.sqlite3";
    setBusy(true);
    runFileTask(this, [target = path, db, q, format](FileResult& result) {
        Store source(db);
        const auto data = source.query(q);
        result.count = data.size();
        if (!data.empty()) export_records(target, data, format);
    }, [this](const FileResult& result) {
        setBusy(false);
        if (!result.error.isEmpty()) { showNotice("导出未完成 · " + result.error, true); return; }
        if (!result.count) { showNotice("所选范围内暂时没有已保存的记录。", true); return; }
        showNotice(QString("已导出 %1 条记录。").arg(result.count));
    });
}

void Dashboard::eraseDevice(const std::string& id) {
    if (busy_ || demo_ || capture_ || id.empty()) throw std::runtime_error("Pause and choose one device");
    CollectorLock lock; // Also refuse deletion while the standalone collector is running.
    const auto deleted = store_->erase_device(id);
    refresh();
    showNotice(QString("已删除该设备的 %1 条历史记录并清除检查点。").arg(deleted));
}

void Dashboard::confirmErase() {
    const auto id = utf8(deleteTarget_->currentData().toString());
    if (demo_ || busy_ || capture_ || id.empty()) return;
    guarded([&] {
        QMessageBox dialog(QMessageBox::Warning, "确认删除设备记录", "", QMessageBox::NoButton, this);
        dialog.setTextFormat(Qt::PlainText);
        dialog.setText(QString("从本机删除此设备的全部 %1 条历史记录和未完成的检查点？").arg(store_->count(id)));
        dialog.setInformativeText("设备标识\n" + text(id) + "\n\n此操作无法撤销。需要保留记录时请先导出。");
        auto* cancel = dialog.addButton("取消", QMessageBox::RejectRole);
        auto* confirm = dialog.addButton("删除该设备的记录", QMessageBox::DestructiveRole);
        dialog.setDefaultButton(cancel);
        dialog.setEscapeButton(cancel);
        dialog.exec();
        if (dialog.clickedButton() == confirm) eraseDevice(id);
    });
}
} // namespace timetrace::ui
