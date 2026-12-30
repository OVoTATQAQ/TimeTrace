#include "dashboard.h"
#include "widgets.h"

#include <QCalendarWidget>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFormLayout>
#include <QListView>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollBar>
#include <QUrl>

namespace timetrace::ui {

void Dashboard::buildWindow() {
    setWindowTitle("TimeTrace");
    setMinimumSize(920, 530);
    const auto available = screen()->availableGeometry().size() - QSize(32, 56);
    resize(QSize(1240, 850).boundedTo(available).expandedTo(minimumSize()));
    auto* root = new QWidget();
    root->setObjectName("body");
    setCentralWidget(root);
    auto* layout = row(0);
    root->setLayout(layout);
    sidebar_ = sidebar();
    layout->addWidget(sidebar_);
    auto* body = bodyLayout_ = column(nullptr, 18);
    body->setContentsMargins(30, 24, 30, 22);
    layout->addLayout(body, 1);
    auto* header = row(12);
    auto* titles = column(nullptr, 4);
    heading_ = label("每日概览", "heading");
    subtitle_ = label({}, "muted");
    subtitle_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    titles->addWidget(heading_);
    titles->addWidget(subtitle_);
    header->addLayout(titles, 1);
    filters_ = new QWidget();
    auto* filterRow = row(6);
    filters_->setLayout(filterRow);
    devices_ = new QComboBox();
    devices_->setObjectName("deviceFilter");
    devices_->setAccessibleName("设备筛选");
    devices_->setFixedWidth(164);
    devices_->setMinimumHeight(34);
    devices_->setView(new QListView);
    previousDay_ = arrow("left", "前一天");
    nextDay_ = arrow("right", "后一天");
    todayButton_ = button("今天");
    todayButton_->setAccessibleName("回到今天");
    todayButton_->setFixedHeight(34);
    date_ = new QDateEdit();
    date_->setAccessibleName("查看日期");
    date_->setObjectName("dateFilter");
    date_->setCalendarPopup(true);
    date_->setDisplayFormat("yyyy-MM-dd");
    date_->setDateRange(QDate(1970, 1, 1), QDate(9999, 12, 31));
    date_->setFixedSize(136, 34);
    date_->setKeyboardTracking(false);
    date_->calendarWidget()->setFirstDayOfWeek(Qt::Monday);
    date_->calendarWidget()->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
    filterRow->addWidget(devices_);
    filterRow->addSpacing(8);
    filterRow->addWidget(previousDay_);
    filterRow->addWidget(date_);
    filterRow->addWidget(nextDay_);
    filterRow->addWidget(todayButton_);
    header->addWidget(filters_);
    body->addLayout(header);

    notice_ = label({}, "tip");
    notice_->setWordWrap(true);
    notice_->hide();
    body->addWidget(notice_);
    scroll_ = new QScrollArea();
    scroll_->setWidgetResizable(true);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    stack_ = new QStackedWidget();
    stack_->addWidget(overviewPage());
    stack_->addWidget(timelinePage());
    stack_->addWidget(appsPage());
    stack_->addWidget(dataPage());
    stack_->addWidget(settingsPage());
    scroll_->setWidget(stack_);
    body->addWidget(scroll_, 1);

    connect(previousDay_, &QPushButton::clicked, this, [this] { setDay(date_->date().addDays(-1)); });
    connect(nextDay_, &QPushButton::clicked, this, [this] { setDay(date_->date().addDays(1)); });
    connect(todayButton_, &QPushButton::clicked, this, [this] { setDay(today()); });
    connect(date_, &QDateEdit::dateChanged, this, [this] {
        if (!updating_) guarded([this]{ refresh(); });
    });
    connect(devices_, &QComboBox::currentIndexChanged, this, [this] {
        if (!updating_) guarded([this]{ refresh(); });
    });
    connect(navigation_, &QButtonGroup::idClicked, this, [this](int id) { navigate(id); });
}

void Dashboard::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if (!sidebar_ || !bodyLayout_) return;
    const bool small = event->size().width() < 1080;
    const bool shortWindow = event->size().height() < 630;
    sidebar_->setFixedWidth(small ? 182 : 208);
    sidebar_->layout()->setContentsMargins(small ? 11 : 16, shortWindow ? 12 : 25,
                                         small ? 11 : 16, shortWindow ? 10 : 20);
    sidebar_->layout()->setSpacing(shortWindow ? 3 : 6);
    for (auto* action : navigation_->buttons()) action->setFixedHeight(shortWindow ? 37 : 45);
    bodyLayout_->setContentsMargins(small ? 18 : 30, shortWindow ? 14 : 24,
                                    small ? 18 : 30, shortWindow ? 14 : 22);
    bodyLayout_->setSpacing(shortWindow ? 12 : 18);
}

QWidget* Dashboard::sidebar() {
    auto* side = new QFrame();
    side->setObjectName("sidebar");
    side->setFixedWidth(208);
    auto* box = column(side, 6);
    box->setContentsMargins(16, 25, 16, 20);
    auto* brand = row(10);
    auto* mark = label("");
    mark->setPixmap(brandIcon().pixmap(37, 37));
    brand->addSpacing(1);
    brand->addWidget(mark);
    brand->addWidget(label("TimeTrace", "brand"));
    brand->addStretch();
    box->addLayout(brand);
    box->addSpacing(28);
    navigation_ = new QButtonGroup(this);
    const QStringList names = {"每日概览", "时间轴", "应用统计", "数据管理", "记录设置"};
    const QStringList icons = {"overview", "timeline", "apps", "data", "settings"};
    for (int i = 0; i < names.size(); ++i) {
        if (i == 3) {
            box->addSpacing(12);
            box->addWidget(separator());
            box->addSpacing(12);
        }
        auto* action = button("   " + names[i], "nav");
        action->setAccessibleName(names[i]);
        action->setProperty("pageIndex", i);
        action->setFixedHeight(45);
        action->setCheckable(true);
        action->setIconSize(QSize(20, 20));
        action->setIcon(glyph(icons[i]));
        connect(action, &QPushButton::toggled, this, [action, icon = icons[i]](bool checked) {
            action->setIcon(glyph(icon, checked ? QColor("#11786C") : QColor("#526875")));
        });
        navigation_->addButton(action, i);
        box->addWidget(action);
    }
    navigation_->button(0)->setChecked(true);
    box->addStretch();
    auto* statusBlock = new QFrame();
    statusBlock->setStyleSheet("QFrame#recordPanel{background:#F2F6F7;border-radius:12px;}");
    statusBlock->setObjectName("recordPanel");
    auto* panel = column(statusBlock, 12, 13);
    auto* state = row(8);
    statusDot_ = label("");
    statusDot_->setFixedSize(9, 9);
    status_ = label("尚未记录");
    status_->setStyleSheet("font-size:13px;font-weight:600;color:#304C57;");
    state->addWidget(statusDot_);
    state->addWidget(status_);
    state->addStretch();
    panel->addLayout(state);
    toggle_ = button("开始记录", "primary", "play");
    toggle_->setAccessibleName("开始记录");
    panel->addWidget(toggle_);
    box->addWidget(statusBlock);
    demoSwitch_ = button("浏览示例数据", "link");
    connect(toggle_, &QPushButton::clicked, this, [this] {
        guarded([this] { if (demo_) setDemo(false); else setRecording(!capture_); });
    });
    connect(demoSwitch_, &QPushButton::clicked, this, [this] { guarded([this]{ setDemo(!demo_); }); });
    box->addWidget(demoSwitch_);
    zoneLabel_ = label("本地存储  ·  UTC+08:00", "caption");
    zoneLabel_->setAlignment(Qt::AlignCenter);
    box->addWidget(zoneLabel_);
    return side;
}

QWidget* Dashboard::overviewPage() {
    auto* root = page();
    auto* outer = contents(root);
    intro_ = new QWidget();
    outer->addWidget(intro_, 1);
    auto* welcome = column(intro_, 16);
    auto* tint = card(welcome, 0, 28, 14);
    tint->setObjectName("tint");
    auto* starter = contents(tint);
    auto* introTitle = label("从第一段使用记录开始", "section");
    introTitle->setStyleSheet("font-size:23px;color:#164A45;font-weight:700;");
    starter->addWidget(introTitle);
    starter->addWidget(paragraph("点击「开始记录」后，TimeTrace 会在本机保存前台程序名和使用时段。你可以随时暂停，也可以先用示例浏览完整的一周。"));
    auto* actions = row();
    auto* first = button("开始记录", "primary", "play");
    auto* sample = button("先看示例");
    auto* load = button("导入已有记录", {}, "import");
    actions->addWidget(first);
    actions->addWidget(sample);
    actions->addWidget(load);
    actions->addStretch();
    starter->addLayout(actions);
    connect(first, &QPushButton::clicked, this, [this]{ guarded([this]{ setRecording(true); }); });
    connect(sample, &QPushButton::clicked, this, [this]{ setDemo(true); });
    connect(load, &QPushButton::clicked, this, [this]{ startImport(); });

    auto* illustration = card(welcome, 0, 24, 12);
    auto* exampleTitle = titleRow(illustration, "同时用电脑和手机，怎么算时间？");
    exampleTitle->addWidget(label("虚构示例", "badge"));
    auto* example = new Timeline();
    const auto day = forDay(QDate(2026, 10, 26), 480);
    const auto at = [&](int minute){ return day.begin + minute * 60'000LL; };
    example->setData({{"pc", "demo-pc", "windows:Code.exe", at(540), at(660)},
                      {"phone", "demo-phone", "android:com.tencent.weread", at(630), at(690),
                       "android_usage_events", "observed"}}, day);
    example->setZoom(3);
    example->pan(1);
    example->setAttribute(Qt::WA_TransparentForMouseEvents);
    contents(illustration)->addWidget(example);
    contents(illustration)->addWidget(separator());
    auto* math = row();
    math->addWidget(label("设备累计  3 小时", "muted"));
    math->addWidget(label("−", "muted"));
    math->addWidget(label("重叠  30 分钟", "muted"));
    math->addStretch();
    math->addWidget(label("去重用时  2 小时 30 分钟", "section"));
    contents(illustration)->addLayout(math);

    auto* help = card(welcome, 0, 22, 12);
    auto* options = titleRow(help, "由你控制记录范围");
    auto* setup = button("设置排除应用  →", "link");
    options->addWidget(setup);
    connect(setup, &QPushButton::clicked, this, [this]{ navigate(4); });
    contents(help)->addWidget(paragraph("不保存窗口标题、网址、按键内容或截图。手机记录需手动导入，数据不会自动上传。"));
    welcome->addStretch();

    overviewBody_ = new QWidget();
    auto* layout = column(overviewBody_, 16);
    outer->addWidget(overviewBody_, 1);
    auto* metrics = row(14);
    const QStringList names = {"去重用时", "设备累计", "重复计入"};
    const QStringList hints = {"至少一台设备活跃的时间", "各设备分别去重后相加", "设备累计减去重用时"};
    const QStringList icons = {"clock", "devices", "overlap"};
    const QStringList colors = {"#11796D", "#536FC3", "#BC7744"};
    const QStringList fills = {"#DAF1E9", "#EDF0FD", "#FFF0E0"};
    for (int i = 0; i < 3; ++i) {
        auto* frame = card(metrics, 1, 18, 7);
        if (i == 0) frame->setObjectName("tint");
        auto* box = contents(frame);
        auto* top = row(9);
        auto* icon = label("");
        icon->setFixedSize(29, 29);
        icon->setStyleSheet("background:" + fills[i] + ";border-radius:8px;");
        icon->setAlignment(Qt::AlignCenter);
        icon->setPixmap(glyph(icons[i], QColor(colors[i]), 19).pixmap(19, 19));
        top->addWidget(icon);
        auto* name = label(names[i]);
        name->setStyleSheet("font-size:14px;font-weight:600;color:#355260;");
        top->addWidget(name);
        top->addStretch();
        box->addLayout(top);
        metrics_[i] = label("—");
        metrics_[i]->setAccessibleName(names[i]);
        metrics_[i]->setTextFormat(Qt::RichText);
        metrics_[i]->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        metrics_[i]->setMinimumHeight(41);
        descriptions_[i] = label(hints[i], "caption");
        box->addWidget(metrics_[i]);
        box->addWidget(descriptions_[i]);
    }
    layout->addLayout(metrics);

    auto* activity = card(layout, 0, 19, 7);
    auto* trackHeader = titleRow(activity, "设备时间轴");
    auto* details = button("查看明细  →", "link");
    trackHeader->addWidget(details);
    connect(details, &QPushButton::clicked, this, [this]{ navigate(1); });
    overviewTimeline_ = new Timeline();
    overviewTimeline_->setObjectName("overviewTimeline");
    overviewTimeline_->selected = [this](const auto& app, Millis at){ showApp(app, at); };
    contents(activity)->addWidget(overviewTimeline_);
    infoPanel_ = new QWidget();
    auto* deviceInfo = row(20);
    infoPanel_->setLayout(deviceInfo);
    for (auto& total : deviceTotals_) {
        total = label({}, "muted");
        deviceInfo->addWidget(total);
    }
    deviceInfo->addStretch();
    deviceInfo->addWidget(label("空白时段未记录", "caption"));
    contents(activity)->addWidget(infoPanel_);

    auto* lower = row(16);
    auto* apps = card(lower, 11, 19, 7);
    auto* appHeader = titleRow(apps, "常用应用", "前 5 名");
    auto* allApps = button("全部应用  →", "link");
    connect(allApps, &QPushButton::clicked, this, [this]{ navigate(2); });
    appHeader->addWidget(allApps);
    top_ = new AppBars();
    top_->setObjectName("topApps");
    top_->selected = [this](const auto& id){ showApp(id); };
    contents(apps)->addWidget(top_, 1);
    auto* week = card(lower, 10, 19, 7);
    auto* weekHeader = titleRow(week, "近七天", "去重用时");
    weekTotal_ = label({}, "caption");
    weekHeader->addWidget(weekTotal_);
    week_ = new WeekChart();
    week_->setObjectName("weekChart");
    week_->selected = [this](QDate day){ setDay(day); };
    contents(week)->addWidget(week_, 1);
    layout->addLayout(lower, 1);
    return root;
}

QWidget* Dashboard::timelinePage() {
    auto* root = page();
    auto* layout = contents(root);
    auto* tracks = card(layout, 0, 19, 10);
    auto* controls = titleRow(tracks, "活动分布");
    rangeLabel_ = label({}, "muted");
    earlier_ = arrow("left", "向前移动时间窗口");
    later_ = arrow("right", "向后移动时间窗口");
    zoom_ = new QComboBox();
    zoom_->setObjectName("timelineZoom");
    zoom_->setAccessibleName("时间轴缩放");
    for (auto hours : {24,12,6,3}) zoom_->addItem(QString("%1 小时").arg(hours), hours);
    zoom_->setMinimumWidth(108);
    controls->addWidget(rangeLabel_);
    controls->addWidget(earlier_);
    controls->addWidget(later_);
    controls->addWidget(zoom_);
    detailsTimeline_ = new Timeline();
    detailsTimeline_->setObjectName("activityTimeline");
    detailsTimeline_->rangeChanged = [this] {
        rangeLabel_->setText(detailsTimeline_->rangeText());
        earlier_->setEnabled(detailsTimeline_->canPan(-1));
        later_->setEnabled(detailsTimeline_->canPan(1));
    };
    detailsTimeline_->selected = [this](const auto& app, Millis at){ showApp(app, at); };
    contents(tracks)->addWidget(detailsTimeline_);
    contents(tracks)->addWidget(label("悬停查看区间，点击筛选应用。同设备连续使用会合并，点状纹理表示估算。", "caption"));
    connect(zoom_, &QComboBox::currentIndexChanged, this, [this] { detailsTimeline_->setZoom(zoom_->currentData().toInt()); });
    connect(earlier_, &QPushButton::clicked, this, [this] { detailsTimeline_->pan(-1); });
    connect(later_, &QPushButton::clicked, this, [this] { detailsTimeline_->pan(1); });
    detailsTimeline_->rangeChanged();

    auto* detail = card(layout, 1);
    auto* bar = titleRow(detail, "记录明细");
    recordCount_ = label({}, "muted");
    bar->insertWidget(1, recordCount_);
    timelineFilter_ = new QComboBox();
    timelineFilter_->setMinimumWidth(230);
    timelineFilter_->setObjectName("appFilter");
    timelineFilter_->setAccessibleName("按应用筛选区间");
    bar->addWidget(timelineFilter_);
    auto* reset = button("重置");
    bar->addWidget(reset);
    connect(reset, &QPushButton::clicked, this, [this]{
        timelineFilter_->setCurrentIndex(0);
        zoom_->setCurrentIndex(0);
    });
    records_ = table({"开始", "结束", "应用", "设备", "使用时长"});
    records_->setObjectName("records");
    records_->setColumnWidth(0, 99);
    records_->setColumnWidth(1, 99);
    records_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    records_->setColumnWidth(3, 166);
    records_->setColumnWidth(4, 151);
    contents(detail)->addWidget(records_, 1);
    connect(timelineFilter_, &QComboBox::currentIndexChanged, this, [this]{
        if (!updating_) refreshTimeline();
    });
    return root;
}

QWidget* Dashboard::appsPage() {
    auto* root = page();
    auto* frame = card(contents(root), 1);
    auto* head = titleRow(frame, "应用排行");
    appCount_ = label({}, "muted");
    head->insertWidget(1, appCount_);
    search_ = new QLineEdit();
    search_->setClearButtonEnabled(true);
    search_->setObjectName("appSearch");
    search_->setPlaceholderText("搜索名称、文件名或包名");
    search_->setAccessibleName("搜索应用");
    search_->setFixedWidth(242);
    head->addWidget(search_);
    contents(frame)->addWidget(paragraph("同一应用的重叠时段只算一次。多应用可同时使用，占比之和可能超过 100%。双击一行查看明细。"));
    ranking_ = table({"排序", "应用", "应用标识", "使用时长", "占去重用时"});
    ranking_->setObjectName("ranking");
    ranking_->setColumnWidth(0, 66);
    ranking_->setColumnWidth(1, 190);
    ranking_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    ranking_->setColumnWidth(3, 154);
    ranking_->setColumnWidth(4, 120);
    contents(frame)->addWidget(ranking_, 1);
    connect(search_, &QLineEdit::textChanged, this, [this]{ refreshApps(); });
    connect(ranking_, &QTableWidget::cellActivated, this, [this](int r, int) {
        if (auto* entry = ranking_->item(r, 2)) showApp(utf8(entry->text()));
    });
    return root;
}

QWidget* Dashboard::dataPage() {
    auto* root = page();
    auto* layout = contents(root);
    auto* local = card(layout);
    auto* head = titleRow(local, "本地数据库");
    auto* open = button("打开文件夹", {}, "folder");
    head->addWidget(open);
    dbDetails_ = label("", "muted");
    dbPath_ = paragraph("");
    dbPath_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    contents(local)->addWidget(dbDetails_);
    contents(local)->addWidget(dbPath_);
    connect(open, &QPushButton::clicked, this, [this] {
        if (demo_) { showNotice("示例只在内存中展示。退出示例后可查看本地数据。"); return; }
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdWString(folder_.wstring()))))
            showNotice("无法打开数据目录，请复制路径后手动打开。", true);
    });
    auto* input = card(layout);
    auto* importHead = titleRow(input, "导入使用记录");
    importButton_ = button("选择 JSONL 文件", {}, "import");
    importHead->addWidget(importButton_);
    contents(input)->addWidget(paragraph("可导入 Android 快照或 Windows 旧日志。重复区间只保留一份，冲突和坏行会列出行号。"));
    connect(importButton_, &QPushButton::clicked, this, [this]{ startImport(); });

    auto* output = card(layout);
    titleRow(output, "导出记录");
    auto* options = row();
    exportScope_ = new QComboBox();
    exportScope_->setObjectName("exportScope");
    exportScope_->addItems({"当前日期和设备", "全部历史记录"});
    exportScope_->setAccessibleName("导出范围");
    format_ = new QComboBox();
    format_->addItems({"JSONL  ·  可重新导入", "CSV  ·  适用于表格"});
    format_->setAccessibleName("导出格式");
    options->addWidget(exportScope_, 2);
    options->addWidget(format_, 2);
    options->addStretch(1);
    exportButton_ = button("导出文件", "primary", "export");
    options->addWidget(exportButton_);
    contents(output)->addLayout(options);
    contents(output)->addWidget(paragraph("仅导出已落盘区间。跨日记录保留完整边界，备份前可先暂停。文件含个人作息，请妥善保管。"));
    connect(exportButton_, &QPushButton::clicked, this, [this]{ startExport(); });

    auto* remove = card(layout);
    auto* line = titleRow(remove, "删除设备记录");
    deleteTarget_ = new QComboBox();
    deleteTarget_->setObjectName("deleteTarget");
    deleteTarget_->setMinimumWidth(280);
    deleteTarget_->setAccessibleName("选择要删除记录的设备");
    line->addWidget(deleteTarget_);
    deleteButton_ = button("删除记录", "danger");
    line->addWidget(deleteButton_);
    contents(remove)->addWidget(paragraph("删除所选设备在本机数据库中的全部历史和检查点。原始 JSONL、手机数据和导出副本不会改变。"));
    connect(deleteButton_, &QPushButton::clicked, this, [this]{ confirmErase(); });
    connect(deleteTarget_, &QComboBox::currentIndexChanged, this, [this]{
        deleteButton_->setEnabled(!demo_ && !busy_ && !capture_ && deleteTarget_->currentIndex() > 0);
    });
    layout->addStretch();
    return root;
}

QWidget* Dashboard::settingsPage() {
    auto* root = page();
    auto* layout = contents(root);
    auto* prefs = card(layout, 0, 22, 15);
    titleRow(prefs, "记录与显示");
    auto* line = row(14);
    line->addWidget(label("空闲阈值"));
    idle_ = new QSpinBox();
    idle_->setObjectName("idleSeconds");
    idle_->setAccessibleName("空闲阈值（秒）");
    idle_->setRange(5, 86400);
    idle_->setSuffix(" 秒");
    idle_->setFixedWidth(137);
    line->addWidget(idle_);
    line->addSpacing(20);
    line->addWidget(label("显示时区"));
    zone_ = new QComboBox();
    zone_->setObjectName("timeZone");
    zone_->setAccessibleName("显示时区");
    for (int m = -840; m <= 840; m += 15) zone_->addItem(offsetLabel(m), m);
    zone_->setFixedWidth(155);
    line->addWidget(zone_);
    line->addStretch();
    contents(prefs)->addLayout(line);
    contents(prefs)->addWidget(paragraph("超过阈值未操作键盘或鼠标时暂停计时，看视频时也可能触发。时区采用固定 UTC 偏移，只影响日期和统计显示。"));
    contents(prefs)->addWidget(separator());
    contents(prefs)->addWidget(label("排除 Windows 应用", "section"));
    contents(prefs)->addWidget(paragraph("每行一个可执行文件名，例如 Weixin.exe。忽略大小写，只影响今后在本机采集的记录。"));
    exclusions_ = new QPlainTextEdit();
    exclusions_->setObjectName("exclusions");
    exclusions_->setAccessibleName("排除的可执行文件名");
    exclusions_->setPlaceholderText("Weixin.exe\nPrivateApp.exe");
    exclusions_->setMinimumHeight(90);
    exclusions_->setMaximumHeight(135);
    contents(prefs)->addWidget(exclusions_);
    auto* saveLine = row();
    hideOnClose_ = new QCheckBox("关闭窗口时留在系统托盘（仅本次运行）");
    hideOnClose_->setEnabled(tray_ != nullptr);
    connect(hideOnClose_, &QCheckBox::toggled, this, [this]{ if (initialized_ && !updating_) updateStatus(); });
    saveLine->addWidget(hideOnClose_);
    saveLine->addStretch();
    saveSettings_ = button("保存设置", "primary");
    saveLine->addWidget(saveSettings_);
    contents(prefs)->addLayout(saveLine);
    connect(saveSettings_, &QPushButton::clicked, this, [this]{ saveSettings(); });

    auto* privacy = card(layout);
    titleRow(privacy, "隐私与存储");
    contents(privacy)->addWidget(paragraph("每次启动默认暂停。只记录前台可执行文件名和起止时间，不记录窗口标题、网址、键盘内容或截图。所有数据保存在本机，不会自动上传。"));
    contents(privacy)->addWidget(label("TimeTrace   ·   0.1.0-dev   ·   Qt " QT_VERSION_STR, "caption"));
    layout->addStretch();
    return root;
}

} // namespace timetrace::ui
