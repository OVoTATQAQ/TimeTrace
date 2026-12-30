#include "dashboard.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QLocale>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

using namespace timetrace;
using namespace timetrace::ui;

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setApplicationName("TimeTrace");
    QApplication::setApplicationVersion("0.1.0-dev");
    QLocale::setDefault(QLocale(QLocale::Chinese, QLocale::China));
    installStyle();
    QCommandLineParser cli;
    cli.setApplicationDescription("本机应用使用时间与跨设备统计");
    cli.addHelpOption();
    cli.addVersionOption();
    cli.addOption({"demo", "只显示内存中的示例，退出示例才打开本机数据。"});
    cli.addOption({"data-dir", "指定本机数据目录。", "folder"});
    cli.addOption({"smoke-test", "使用临时目录检查界面并自动退出。"});
    cli.process(app);
    const bool smoke = cli.isSet("smoke-test");
    try {
        std::unique_ptr<QTemporaryDir> temp;
        fs::path folder;
        if (cli.isSet("data-dir") && cli.value("data-dir").trimmed().isEmpty())
            throw std::invalid_argument("--data-dir cannot be empty");
        if (smoke) {
            temp = std::make_unique<QTemporaryDir>();
            if (!temp->isValid()) return 2;
            folder = temp->path().toStdWString();
        } else folder = cli.isSet("data-dir") ? fs::path(cli.value("data-dir").toStdWString()) : default_folder();
        Dashboard window(folder, cli.isSet("demo") || smoke);
        if (smoke) window.setAttribute(Qt::WA_DontShowOnScreen);
        window.show();
        if (smoke) {
            QTimer::singleShot(175, &window, [&] {
                try {
                    bool ok = !window.grab().isNull() && !window.isRecording() && window.isDemo();
                    for (int page = 1; page < 5; ++page) {
                        window.navigate(page);
                        ok = ok && !window.grab().isNull();
                    }
                    window.setDemo(false);
                    ok = ok && !window.isRecording() && fs::exists(folder / L"timetrace.sqlite3");
                    app.exit(ok ? 0 : 1);
                } catch (const std::exception&) {
                    app.exit(1);
                }
            });
        }
        return app.exec();
    } catch (const std::exception& e) {
        if (!smoke)
            QMessageBox::critical(nullptr, "TimeTrace 无法启动", "请检查数据目录和数据库。\n" + QString::fromUtf8(e.what()));
        return 1;
    }
}
