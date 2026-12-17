#include "visuals.h"

#include <QApplication>
#include <QFontDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QStyleFactory>
#include <QTime>
#include <QToolTip>

#include <algorithm>

namespace timetrace::ui {

QString text(const std::string& value) { return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size())); }
std::string utf8(const QString& value) { return value.toUtf8().toStdString(); }

Query forDay(const QDate& date, int offset) {
    return calendar_day(date.year(), static_cast<unsigned>(date.month()),
                        static_cast<unsigned>(date.day()), offset);
}

QString appName(const std::string& id) {
    QString name = text(id);
    if (name.startsWith("windows:")) {
        name.remove(0, 8);
        if (name.endsWith(".exe", Qt::CaseInsensitive)) name.chop(4);
    } else if (name.startsWith("android:")) {
        name.remove(0, 8);
        static const QMap<QString, QString> labels = {
            {"com.tencent.mm", "微信"}, {"com.tencent.mobileqq", "QQ"},
            {"com.android.chrome", "Chrome"}, {"tv.danmaku.bili", "哔哩哔哩"},
            {"com.tencent.weread", "微信读书"}, {"com.netease.cloudmusic", "网易云音乐"},
            {"org.mozilla.firefox", "Firefox"}, {"com.google.android.youtube", "YouTube"}
        };
        if (labels.contains(name)) return labels.value(name);
    }
    if (name.compare("Code", Qt::CaseInsensitive) == 0) return "Visual Studio Code";
    if (name.compare("msedge", Qt::CaseInsensitive) == 0) return "Microsoft Edge";
    if (name.compare("chrome", Qt::CaseInsensitive) == 0) return "Chrome";
    if (name.compare("Weixin", Qt::CaseInsensitive) == 0) return "微信";
    return name.isEmpty() ? text(id) : name;
}

QString duration(Millis ms, bool seconds) {
    const auto h = ms / 3600000;
    const auto m = ms / 60000 % 60;
    const auto s = ms / 1000 % 60;
    if (ms <= 0) return "0 分钟";
    if (ms < 1000) return "不足 1 秒";
    QString value;
    if (h) value += QString::number(h) + " 小时 ";
    if (m || (h && !seconds)) value += QString::number(m) + " 分钟 ";
    if ((seconds && s) || ms < 60000) value += QString::number(s) + " 秒";
    return value.trimmed();
}

QString compact(Millis ms) {
    if (ms > 0 && ms < 1000) return "<1s";
    if (ms < 60000) return QString::number(ms / 1000) + "s";
    if (ms < 3600000) return QString::number(ms / 60000) + "m";
    return QString("%1h %2m").arg(ms / 3600000).arg(ms / 60000 % 60, 2, 10, QChar('0'));
}

QString clockLabel(Millis at, Millis midnight) {
    if (at == midnight + 86400000) return "24:00:00";
    return QTime::fromMSecsSinceStartOfDay(static_cast<int>(at - midnight)).toString("HH:mm:ss");
}

QString offsetLabel(int minutes) {
    return QString("UTC%1%2:%3").arg(minutes < 0 ? "-" : "+")
        .arg(std::abs(minutes) / 60, 2, 10, QChar('0')).arg(std::abs(minutes) % 60, 2, 10, QChar('0'));
}

QString deviceName(const std::string& id, bool android) {
    if (id == "demo-pc") return "Windows";
    if (id == "demo-phone") return "Android";
    return QString("%1 · %2").arg(android ? "Android" : "Windows", text(id).left(6));
}

QColor appColor(const std::string& id) {
    static const std::array<QColor, 10> palette = {
        QColor("#167F76"), QColor("#5F73D3"), QColor("#DB9154"), QColor("#A176CC"),
        QColor("#3197BF"), QColor("#D56D83"), QColor("#719742"), QColor("#507AA3"),
        QColor("#3FAE98"), QColor("#92715E")
    };
    static const std::map<std::string, int> known = {
        {"windows:Code.exe", 0}, {"windows:chrome.exe", 1}, {"windows:Obsidian.exe", 3},
        {"windows:Weixin.exe", 8}, {"android:com.tencent.mm", 8}, {"android:com.tencent.weread", 2},
        {"android:tv.danmaku.bili", 5}, {"windows:osu!.exe", 5}, {"windows:explorer.exe", 7},
        {"android:com.netease.cloudmusic", 4}, {"windows:Shotcut.exe", 4}
    };
    if (const auto it = known.find(id); it != known.end()) return palette[it->second];
    unsigned hash = 2166136261u;
    for (unsigned char c : id) hash = (hash ^ c) * 16777619u;
    return palette[hash % palette.size()];
}

QIcon brandIcon() {
    QIcon result;
    for (int size : {16, 24, 32, 40, 48, 64, 128, 256}) {
        QPixmap pix(size, size);
        pix.fill(Qt::transparent);
        QPainter p(&pix);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(size / 48., size / 48.);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#103A43"));
        p.drawRoundedRect(QRectF(1, 1, 46, 46), 12, 12);
        p.setPen(QPen(QColor("#6EE2C0"), 3.8, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(10, 10, 28, 28), 90 * 16, -270 * 16);
        p.setPen(QPen(Qt::white, 3.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF{{24, 17}, {24, 24}, {31, 28}});
        p.drawLine(10, 15, 16, 15);
        p.end();
        result.addPixmap(pix);
    }
    return result;
}

QIcon glyph(const QString& name, QColor color, int size) {
    QPixmap pix(size * 2, size * 2);
    pix.fill(Qt::transparent);
    pix.setDevicePixelRatio(2);
    QPainter p(&pix);
    p.scale(size / 24., size / 24.);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(color, 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (name == "overview") {
        for (int x : {3, 14}) for (int y : {3, 14}) p.drawRoundedRect(QRectF(x, y, 7, 7), 1.7, 1.7);
    } else if (name == "timeline") {
        p.drawLine(4, 3, 4, 21);
        for (int i = 0; i < 3; ++i) {
            const int x = i == 1 ? 12 : 8;
            p.drawRoundedRect(QRectF(x, 3.5 + i * 7, i == 0 ? 8 : 9, 3), 1.5, 1.5);
        }
    } else if (name == "apps") {
        for (int i = 0; i < 3; ++i)
            p.drawRoundedRect(QRectF(3 + i * 7, 12 - (i == 1 ? 9 : i == 2 ? 4 : 0), 4,
                                     8 + (i == 1 ? 9 : i == 2 ? 4 : 0)), 1, 1);
    } else if (name == "data") {
        p.drawEllipse(QRectF(3.5, 3, 17, 6));
        for (int y : {6, 12}) {
            p.drawLine(QPointF(3.5, y), QPointF(3.5, y + 6));
            p.drawLine(QPointF(20.5, y), QPointF(20.5, y + 6));
            p.drawArc(QRectF(3.5, y + 3, 17, 6), 180 * 16, 180 * 16);
        }
    } else if (name == "settings") {
        for (int i = 0; i < 3; ++i) {
            int y = 5 + i * 7, x = i == 1 ? 15 : 9;
            p.drawLine(3, y, x - 3, y);
            p.drawLine(x + 3, y, 21, y);
            p.drawEllipse(QPointF(x, y), 2.6, 2.6);
        }
    } else if (name == "pc") {
        p.drawRoundedRect(QRectF(2, 4, 20, 13), 2, 2);
        p.drawLine(12, 17, 12, 21);
        p.drawLine(8, 21, 16, 21);
    } else if (name == "phone") {
        p.drawRoundedRect(QRectF(6, 1.8, 12, 20.4), 2.5, 2.5);
        p.drawLine(11, 19, 13, 19);
    } else if (name == "play") {
        p.setBrush(color);
        p.drawPolygon(QPolygonF{{7, 4.5}, {19, 12}, {7, 19.5}});
    } else if (name == "pause") {
        p.setBrush(color);
        for (int x : {6, 15}) p.drawRoundedRect(QRectF(x, 5, 3, 14), 1, 1);
    } else if (name == "left" || name == "right") {
        if (name == "left") { p.translate(24, 0); p.scale(-1, 1); }
        p.drawPolyline(QPolygonF{{9, 5}, {16, 12}, {9, 19}});
    } else if (name == "calendar") {
        p.drawRoundedRect(QRectF(3, 5, 18, 16), 2, 2);
        p.drawLine(3, 10, 21, 10);
        p.drawLine(8, 3, 8, 7); p.drawLine(16, 3, 16, 7);
    } else if (name == "export" || name == "import") {
        p.drawPolyline(QPolygonF{{3, 15}, {3, 20}, {21, 20}, {21, 15}});
        if (name == "export") { p.translate(0, 18); p.scale(1, -1); }
        p.drawLine(12, 3, 12, 15);
        p.drawPolyline(QPolygonF{{7, 10}, {12, 15}, {17, 10}});
    } else if (name == "clock") {
        p.drawEllipse(QRectF(3, 3, 18, 18));
        p.drawPolyline(QPolygonF{{12, 7}, {12, 12}, {16, 14}});
    } else if (name == "overlap") {
        p.drawEllipse(QRectF(2, 5, 14, 14));
        p.drawEllipse(QRectF(8, 5, 14, 14));
    } else if (name == "devices") {
        p.drawRoundedRect(QRectF(2, 4, 14, 11), 1.5, 1.5);
        p.drawRoundedRect(QRectF(12, 9, 10, 12), 1.5, 1.5);
        p.drawLine(9, 15, 9, 19); p.drawLine(5, 19, 9, 19);
    } else if (name == "folder") {
        p.drawPolygon(QPolygonF{{2, 5}, {9, 5}, {11, 8}, {22, 8}, {22, 20}, {2, 20}});
    }
    p.end();
    return QIcon(pix);
}

void installStyle() {
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QFont font("Microsoft YaHei UI");
    font.setPixelSize(14);
    QApplication::setFont(font);
    QApplication::setWindowIcon(brandIcon());
    QPalette palette = QApplication::style()->standardPalette();
    palette.setColor(QPalette::Window, QColor("#F5F7FA"));
    palette.setColor(QPalette::WindowText, QColor("#192E3B"));
    palette.setColor(QPalette::Text, QColor("#192E3B"));
    palette.setColor(QPalette::Base, Qt::white);
    palette.setColor(QPalette::Button, Qt::white);
    palette.setColor(QPalette::ButtonText, QColor("#192E3B"));
    palette.setColor(QPalette::Highlight, QColor("#167F76"));
    palette.setColor(QPalette::HighlightedText, Qt::white);
    QApplication::setPalette(palette);
    qApp->setStyleSheet(R"qss(
QWidget { color: #1B3240; }
QMainWindow, QWidget#body, QWidget#page, QScrollArea, QStackedWidget { background: #F5F7FA; border: 0; }
QFrame#sidebar { background: #FFFFFF; border-right: 1px solid #E3E9ED; }
QFrame#card { background: #FFFFFF; border: 1px solid #E0E7EB; border-radius: 15px; }
QFrame#tint { background: #E9F6F1; border: 1px solid #D3EBE2; border-radius: 14px; }
QFrame#line { background: #E7EBEF; border: 0; }
QLabel { background: transparent; border: 0; }
QLabel#brand { font-family: 'Segoe UI'; color:#123B43; font-size:22px; font-weight:700; }
QLabel#heading { color: #142E3C; font-weight: 700; font-size: 25px; }
QLabel#section { color: #172F3E; font-size: 16px; font-weight: 600; }
QLabel#muted, QCheckBox { color: #617482; font-size: 13px; }
QLabel#caption { color: #6B7D89; font-size: 12px; }
QLabel#badge { background: #E4F5EE; color: #137163; font-size: 12px; font-weight:600; padding:4px 8px; border-radius:6px; }
QLabel#tip { background: #E4F5EE; color: #176D60; border:1px solid #D2E9E1; padding: 10px 13px; border-radius: 9px; }
QLabel#warning { background: #FFF3DB; color: #805412; border:1px solid #F6DFAC; padding: 10px 13px; border-radius: 9px; }
QPushButton, QToolButton { background: #FFFFFF; border: 1px solid #DCE4E8; border-radius: 8px; padding: 7px 13px; color:#284352; font-size:13px; font-weight:500; }
QPushButton:hover, QToolButton:hover { background:#F2F7F8; border-color:#C3D4D9; }
QPushButton:pressed, QToolButton:pressed { background:#E3EFEE; }
QPushButton:focus, QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDateEdit:focus, QPlainTextEdit:focus { border-color:#218E83; }
QPushButton#primary { background:#117B70; border:1px solid #117B70; color:white; font-weight:600; padding:9px 15px; }
QPushButton#primary:hover { background:#0C695F; }
QPushButton#danger { color:#B23B4D; background:#FFF9F9; border-color:#F2DADC; }
QPushButton#danger:hover { background:#FFECEC; }
QPushButton#nav { border:0; background:transparent; color:#536876; text-align:left; font-size:14px; padding:11px 15px; border-radius:9px; }
QPushButton#nav:hover { background:#F2F6F7; }
QPushButton#nav:checked { background:#E4F4EF; color:#0D7569; font-weight:600; }
QPushButton#link { color:#147D72; background:transparent; border:0; padding:5px 4px; }
QPushButton#link:hover { background:#ECF6F3; }
QPushButton#arrow { padding:7px; }
QPushButton:disabled, QPushButton#primary:disabled, QPushButton#danger:disabled { color:#94A1AA; background:#F1F4F6; border-color:#E5EBEF; }
QComboBox, QLineEdit, QDateEdit, QSpinBox, QPlainTextEdit { border:1px solid #DCE4E8; background:#FFFFFF; border-radius:8px; padding:7px 10px; selection-background-color:#157B70; font-size:13px; }
QComboBox::drop-down, QDateEdit::drop-down { width:26px; border:0; }
QComboBox::down-arrow, QDateEdit::down-arrow, QSpinBox::down-arrow { image:url(:/controls/down.xpm); width:10px; height:6px; }
QSpinBox::up-arrow { image:url(:/controls/up.xpm); width:10px; height:6px; }
QSpinBox::up-button, QSpinBox::down-button { width:25px; border:0; background:transparent; }
QSpinBox::up-button:hover, QSpinBox::down-button:hover { background:#E4F4EF; }
QComboBox QAbstractItemView { background:#FFFFFF; border:1px solid #DDE5E9; padding:4px; outline:0; selection-background-color:#E4F4EF; selection-color:#145D58; }
QComboBox QAbstractItemView::item { min-height:28px; padding:4px; }
QTableView { border:0; background:#FFFFFF; gridline-color:#EDF0F2; selection-background-color:#E6F5F0; selection-color:#174D49; outline:0; }
QTableView::item { padding:0px 8px; border-bottom:1px solid #EDF1F3; }
QHeaderView::section { color:#647784; background:#F5F8FA; border:0; padding:9px 8px; font-size:12px; font-weight:600; }
QScrollBar:vertical { width:10px; margin:0; border:0; background:transparent; }
QScrollBar::handle:vertical { background:#CBD6DC; border-radius:4px; min-height:28px; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:transparent; }
QMenu { background:white; border:1px solid #DDE5E9; padding:6px; }
QMenu::item { padding:7px 25px; }
QMenu::item:selected { background:#E8F5F1; color:#17675E; }
QToolTip { background:#173544; color:white; padding:6px; border:0; }
QCalendarWidget QToolButton { background:transparent; color:#1B3240; border:none; }
QCalendarWidget QWidget#qt_calendar_navigationbar { background:#EAF4F1; }
)qss");
}

std::vector<Record> demoRecords(const QDate& anchor, int offset) {
    std::vector<Record> records;
    const auto add = [&](int day, bool phone, const char* app, int start, int minutes) {
        const auto at = forDay(anchor.addDays(day), offset).begin + start * 60000LL;
        records.push_back({"demo-" + std::to_string(records.size()), phone ? "demo-phone" : "demo-pc",
                           app, at, at + minutes * 60000LL,
                           phone ? "android_usage_events" : "windows_foreground_poll", "observed"});
    };
    for (int day = -6; day <= 0; ++day) {
        const int n = day + 6;
        const int work = std::array{36, 80, 67, 113, 50, 92, 109}[n];
        const int evening = std::array{55, 115, 15, 95, 12, 41, 78}[n];
        add(day, true, "android:com.tencent.mm", 456, 12);
        add(day, true, "android:com.tencent.weread", 475, 31);
        add(day, false, "windows:chrome.exe", 514, 29);
        add(day, false, "windows:Code.exe", 545, work);
        add(day, false, "windows:Obsidian.exe", 545 + work, 26);
        add(day, true, "android:com.tencent.mm", 572, 8);
        add(day, true, "android:tv.danmaku.bili", 726, 24);
        add(day, true, "android:com.tencent.weread", 758, 20);
        add(day, false, "windows:chrome.exe", 827, 42);
        add(day, false, "windows:Code.exe", 872, work / 2);
        add(day, true, "android:com.tencent.mm", 878, 9);
        add(day, false, "windows:Shotcut.exe", 945, 34);
        add(day, true, "android:com.netease.cloudmusic", 1074, 18);
        add(day, true, "android:com.tencent.mm", 1100, 16);
        add(day, false, "windows:osu!.exe", 1178, evening);
        add(day, true, "android:com.tencent.weread", 1190, 22);
        add(day, false, "windows:Obsidian.exe", 1300, 24);
        add(day, true, "android:tv.danmaku.bili", 1345, 14);
    }
    std::sort(records.begin(), records.end(), [](const auto& a, const auto& b) { return a.start_ms < b.start_ms; });
    return records;
}
} // namespace timetrace::ui
