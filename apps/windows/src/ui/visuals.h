#pragma once

#include "storage.h"

#include <QColor>
#include <QDate>
#include <QIcon>
#include <QWidget>

#include <array>
#include <functional>

namespace timetrace::ui {

QString text(const std::string& value);
std::string utf8(const QString& value);
QString appName(const std::string& id);
QString duration(Millis milliseconds, bool seconds = false);
QString compact(Millis milliseconds);
QString clockLabel(Millis timestamp, Millis midnight);
QString offsetLabel(int minutes);
QString deviceName(const std::string& id, bool android);
QColor appColor(const std::string& id);
QIcon brandIcon();
QIcon glyph(const QString& name, QColor color = QColor("#496070"), int size = 22);
void installStyle();
std::vector<Record> demoRecords(const QDate& anchor, int offset);
Query forDay(const QDate& date, int offset);

class Timeline final : public QWidget {
public:
    explicit Timeline(QWidget* parent = nullptr);
    void setData(const std::vector<Record>& rows, const Query& query);
    void setZoom(int hours);
    void pan(int step);
    void reveal(Millis at);
    std::function<void(const std::string&, Millis)> selected;
    std::function<void()> rangeChanged;
    [[nodiscard]] QString rangeText() const;
    [[nodiscard]] bool canPan(int step) const;
protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent*) override;
private:
    struct Band {
        std::string id;
        bool android = false;
        std::vector<Record> rows;
    };
    struct Hit { QRectF rect; std::size_t band, row; };
    std::vector<Band> bands_;
    std::vector<Hit> hits_;
    Millis midnight_ = 0;
    int firstHour_ = 0;
    int hours_ = 24;
    int hover_ = -1;
    [[nodiscard]] int hitAt(QPointF pos) const;
};

class WeekChart final : public QWidget {
public:
    explicit WeekChart(QWidget* parent = nullptr);
    void setData(QDate ending, std::array<Millis, 7> days);
    std::function<void(QDate)> selected;
protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent*) override;
private:
    int indexAt(QPointF at) const;
    std::array<Millis, 7> days_{};
    QDate ending_;
    int hover_ = -1;
};

class AppBars final : public QWidget {
public:
    explicit AppBars(QWidget* parent = nullptr);
    void setData(const Summary& stats);
    std::function<void(const std::string&)> selected;
protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent*) override;
private:
    int indexAt(QPointF pos) const;
    std::vector<std::pair<std::string, Millis>> items_;
    int hover_ = -1;
};

} // namespace timetrace::ui
