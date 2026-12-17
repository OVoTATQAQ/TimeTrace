#pragma once

#include "capture.h"
#include "visuals.h"

#include <QMainWindow>
#include <QSystemTrayIcon>
#include <QTimer>

#include <array>
#include <memory>

class QAbstractButton;
class QButtonGroup;
class QCheckBox;
class QCloseEvent;
class QComboBox;
class QDateEdit;
class QFrame;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QVBoxLayout;
class QHBoxLayout;
class QScrollArea;

namespace timetrace::ui {

class Dashboard final : public QMainWindow {
public:
    using Poll = std::function<void(Capture&)>;
    explicit Dashboard(const fs::path& folder, bool demo = false, Poll poll = &Capture::poll);
    ~Dashboard() override;
    void setDemo(bool enabled);
    void setDay(QDate date);
    void navigate(int index);
    void refresh();
    void importPath(const fs::path& path);
    void exportPath(const fs::path& path, Format format, bool all);
    void eraseDevice(const std::string& id);
    [[nodiscard]] bool isRecording() const { return capture_ != nullptr; }
    [[nodiscard]] bool isDemo() const { return demo_; }
    [[nodiscard]] bool isBusy() const { return busy_; }

protected:
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    fs::path folder_;
    std::unique_ptr<Store> store_;
    std::unique_ptr<Capture> capture_;
    Poll poll_;
    Preferences preferences_;
    bool demo_ = false;
    bool busy_ = false;
    bool initialized_ = false;
    bool updating_ = false;
    bool resumedBefore_ = false;
    QDate demoAnchor_, today_;
    std::vector<Record> demoRows_, daily_;
    Query day_;
    Summary stats_;
    QTimer sampleTimer_, refreshTimer_, notificationTimer_;
    QSystemTrayIcon* tray_ = nullptr;
    QAction* trayRecord_ = nullptr;

    QButtonGroup* navigation_{};
    QWidget* sidebar_{};
    QVBoxLayout* bodyLayout_{};
    QStackedWidget* stack_{};
    QScrollArea* scroll_{};
    QLabel *heading_{}, *subtitle_{}, *status_{}, *statusDot_{}, *notice_{}, *zoneLabel_{};
    QPushButton *toggle_{}, *demoSwitch_{}, *nextDay_{}, *previousDay_{}, *todayButton_{};
    QWidget *filters_{}, *intro_{}, *overviewBody_{}, *infoPanel_{};
    QDateEdit* date_{};
    QComboBox* devices_{};
    std::array<QLabel*, 3> metrics_{}, descriptions_{};
    std::array<QLabel*, 2> deviceTotals_{};
    Timeline *overviewTimeline_{}, *detailsTimeline_{};
    WeekChart* week_{};
    AppBars* top_{};
    QLabel *weekTotal_{}, *rangeLabel_{}, *appCount_{}, *recordCount_{};
    QPushButton *earlier_{}, *later_{};
    QComboBox *zoom_{}, *timelineFilter_{};
    QLineEdit* search_{};
    QTableWidget *records_{}, *ranking_{};
    QLabel *dbDetails_{}, *dbPath_{};
    QComboBox *exportScope_{}, *deleteTarget_{}, *format_{};
    QPushButton *importButton_{}, *exportButton_{}, *deleteButton_{}, *saveSettings_{};
    QSpinBox* idle_{};
    QComboBox* zone_{};
    QPlainTextEdit* exclusions_{};
    QCheckBox* hideOnClose_{};

    void buildWindow();
    QWidget* sidebar();
    QWidget* overviewPage();
    QWidget* timelinePage();
    QWidget* appsPage();
    QWidget* dataPage();
    QWidget* settingsPage();
    void makeTray();
    void setRecording(bool on);
    void updateStatus();
    void syncFilters();
    void refreshOverview();
    void refreshTimeline();
    void refreshApps();
    void refreshData();
    void refreshSettings();
    void showApp(const std::string& app, Millis at = -1);
    void showNotice(const QString& message, bool warning = false);
    void startImport();
    void startExport();
    void confirmErase();
    void saveSettings();
    void setBusy(bool busy);
    void finishImport(const ImportResult& result);
    void setRecords(const std::vector<Record>& rows);
    void reportImport(const ImportResult& result, bool legacy = false);
    void fail(const std::exception& error);
    void guarded(const std::function<void()>& operation);
    [[nodiscard]] QDate today() const;
    [[nodiscard]] std::vector<Record> rows(const Query& q, bool includeLive = true) const;
};

} // namespace timetrace::ui
