#include "visuals.h"

#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace timetrace::ui {
namespace {
constexpr int labelWidth = 138;
const QColor ink("#1B3544"), muted("#6B7E8A"), light("#EBF0F3"), teal("#137F72");

QFont chartFont(int px, QFont::Weight weight = QFont::Normal, bool numeric = false) {
    QFont font(numeric ? "Segoe UI" : "Microsoft YaHei UI");
    font.setWeight(weight);
    font.setPixelSize(px);
    return font;
}

void hint(QPainter& painter, QRect area, const QString& value) {
    painter.setPen(muted);
    painter.setFont(chartFont(13));
    painter.drawText(area, Qt::AlignCenter, value);
}

QString deviceTooltip(const QString& name, const Record& row, Millis midnight) {
    const auto start = std::max(row.start_ms, midnight), end = std::min(row.end_ms, midnight + 86400000);
    return QString("<b>%1</b> · %2<br/>%3 – %4　%5")
        .arg(appName(row.app_id).toHtmlEscaped(), name.toHtmlEscaped(),
             clockLabel(start, midnight), clockLabel(end, midnight), duration(end - start, true));
}
} // namespace

Timeline::Timeline(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumHeight(130);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName("按设备排列的活动时间轴");
}

void Timeline::setData(const std::vector<Record>& rows, const Query& query) {
    midnight_ = query.begin;
    bands_.clear();
    hits_.clear();
    hover_ = -1;
    std::map<std::string, std::size_t> lookup;
    for (auto row : rows) {
        if (row.end_ms <= query.begin || row.start_ms >= query.end) continue;
        if (!lookup.contains(row.device_id)) {
            lookup[row.device_id] = bands_.size();
            bands_.push_back({row.device_id, row.source == "android_usage_events", {}});
        }
        auto& list = bands_[lookup.at(row.device_id)].rows;
        if (!list.empty() && list.back().app_id == row.app_id && list.back().confidence == row.confidence &&
            list.back().source == row.source &&
            list.back().end_ms >= row.start_ms) {
            list.back().end_ms = std::max(list.back().end_ms, row.end_ms);
        } else {
            list.push_back(std::move(row));
        }
    }
    std::stable_sort(bands_.begin(), bands_.end(), [](const Band& a, const Band& b) {
        return a.android < b.android;
    });
    setFixedHeight(std::max(115, 45 + 45 * static_cast<int>(bands_.size())));
    update();
}

void Timeline::setZoom(int hours) {
    if (hours != 24 && hours != 12 && hours != 6 && hours != 3) return;
    hours_ = hours;
    firstHour_ = 0;
    if (hours < 24 && !bands_.empty()) {
        auto start = bands_.front().rows.front().start_ms;
        for (const auto& band : bands_) start = std::min(start, band.rows.front().start_ms);
        firstHour_ = std::clamp(static_cast<int>((start - midnight_) / 3600000) - 1, 0, 24 - hours_);
    }
    hover_ = -1;
    if (rangeChanged) rangeChanged();
    update();
}

bool Timeline::canPan(int step) const { return step < 0 ? firstHour_ > 0 : firstHour_ + hours_ < 24; }

void Timeline::reveal(Millis at) {
    if (hours_ == 24) return;
    const auto hour = static_cast<int>((std::max(at, midnight_) - midnight_) / 3600000);
    if (hour >= firstHour_ && hour < firstHour_ + hours_) return;
    firstHour_ = std::clamp(hour - hours_ / 2, 0, 24 - hours_);
    hover_ = -1;
    if (rangeChanged) rangeChanged();
    update();
}

void Timeline::pan(int step) {
    firstHour_ = std::clamp(firstHour_ + step * std::max(1, hours_ / 2), 0, 24 - hours_);
    hover_ = -1;
    if (rangeChanged) rangeChanged();
    update();
}

QString Timeline::rangeText() const {
    return QString("%1:00 – %2:00").arg(firstHour_, 2, 10, QChar('0')).arg(firstHour_ + hours_, 2, 10, QChar('0'));
}

void Timeline::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    hits_.clear();
    if (bands_.empty()) {
        hint(p, rect(), "所选日期和设备没有已记录的活动");
        return;
    }
    const int right = width() - 23;
    const int span = std::max(1, right - labelWidth);
    const auto from = midnight_ + firstHour_ * 3600000LL;
    const Millis to = from + hours_ * 3600000LL;
    const int tick = hours_ == 24 ? (width() > 750 ? 3 : 4) : hours_ == 12 ? 2 : 1;
    p.setFont(chartFont(12, QFont::Medium, true));
    for (int i = 0; i <= hours_; i += tick) {
        const double x = labelWidth + double(span) * i / hours_;
        p.setPen(muted);
        p.drawText(QRectF(x - 25, 1, 50, 21), Qt::AlignCenter,
                   QString("%1:00").arg(firstHour_ + i, 2, 10, QChar('0')));
        p.setPen(QPen(QColor("#E3EBEF"), 1, Qt::DashLine));
        p.drawLine(QPointF(x, 26), QPointF(x, height() - 7));
    }
    for (std::size_t b = 0; b < bands_.size(); ++b) {
        const auto& band = bands_[b];
        const int y = 36 + static_cast<int>(b) * 45;
        auto icon = glyph(band.android ? "phone" : "pc", QColor("#516976"), 18);
        icon.paint(&p, 0, y + 2, 18, 18);
        p.setPen(ink);
        p.setFont(chartFont(13, QFont::Medium));
        const auto name = deviceName(band.id, band.android);
        p.drawText(QRect(25, y - 5, labelWidth - 32, 30), Qt::AlignLeft | Qt::AlignVCenter,
                   p.fontMetrics().elidedText(name, Qt::ElideRight, labelWidth - 34));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#EFF3F5"));
        p.drawRoundedRect(QRectF(labelWidth, y, span, 22), 5, 5);
        for (std::size_t r = 0; r < band.rows.size(); ++r) {
            const auto& row = band.rows[r];
            if (row.end_ms <= from || row.start_ms >= to) continue;
            const double x = labelWidth + (std::max<Millis>(row.start_ms, from) - from) * double(span) / (to - from);
            const double end = labelWidth + (std::min(row.end_ms, to) - from) * double(span) / (to - from);
            QRectF block(x, y, std::max(1.5, end - x - 0.6), 22);
            const auto color = appColor(row.app_id);
            const bool hot = hover_ == static_cast<int>(hits_.size());
            p.setBrush(QBrush(hot ? color.darker(112) : color,
                              row.confidence == "estimated" ? Qt::Dense4Pattern : Qt::SolidPattern));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(block, std::min(3., block.width() / 3.), 3);
            if (block.width() > 82) {
                p.setPen(row.confidence == "estimated" ? ink : Qt::white);
                p.setFont(chartFont(11, QFont::DemiBold));
                p.drawText(block.adjusted(5, 0, -5, 0), Qt::AlignCenter,
                           p.fontMetrics().elidedText(appName(row.app_id), Qt::ElideRight,
                                                       static_cast<int>(block.width()) - 10));
            }
            hits_.push_back({block, b, r});
        }
    }
}

int Timeline::hitAt(QPointF pos) const {
    for (int i = static_cast<int>(hits_.size()) - 1; i >= 0; --i)
        if (hits_[i].rect.contains(pos)) return i;
    return -1;
}

void Timeline::mouseMoveEvent(QMouseEvent* e) {
    const int index = hitAt(e->position());
    if (index != hover_) { hover_ = index; update(); }
    if (index < 0) { unsetCursor(); QToolTip::hideText(); return; }
    setCursor(Qt::PointingHandCursor);
    const auto& hit = hits_[index];
    const auto& band = bands_[hit.band];
    QToolTip::showText(e->globalPosition().toPoint(),
        deviceTooltip(deviceName(band.id, band.android), band.rows[hit.row], midnight_), this);
}

void Timeline::mousePressEvent(QMouseEvent* e) {
    const int index = hitAt(e->position());
    if (index < 0 || !selected || e->button() != Qt::LeftButton) return;
    const auto& hit = hits_[index];
    const auto row = bands_[hit.band].rows[hit.row];
    selected(row.app_id, row.start_ms);
}

void Timeline::leaveEvent(QEvent*) { hover_ = -1; QToolTip::hideText(); update(); }

WeekChart::WeekChart(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumHeight(166);
    setAccessibleName("截至所选日期的七天去重时间");
}

void WeekChart::setData(QDate date, std::array<Millis, 7> days) {
    ending_ = date;
    days_ = days;
    update();
}

void WeekChart::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto high = *std::max_element(days_.begin(), days_.end());
    if (!high) { hint(p, rect(), "这七天暂无记录"); return; }
    const int top = 22, base = height() - 32;
    const int stepHr = std::max(1, static_cast<int>(std::ceil(high / 10800000.0)));
    const double scale = (base - top) / double(stepHr * 10800000LL);
    const double column = (width() - 36) / 7.;
    const double bar = std::min(33., column * 0.53);
    p.setFont(chartFont(11, QFont::Normal, true));
    for (int i = 0; i <= 3; ++i) {
        const double y = base - (base - top) * i / 3.;
        p.setPen(muted);
        p.drawText(QRectF(0, y - 10, 26, 20), Qt::AlignLeft | Qt::AlignVCenter,
                   QString::number(i * stepHr) + "h");
        p.setPen(QPen(light, 1, i == 0 ? Qt::SolidLine : Qt::DashLine));
        p.drawLine(QPointF(30, y), QPointF(width() - 2, y));
    }
    for (int i = 0; i < 7; ++i) {
        const double x = 32 + column * (i + .5);
        const auto h = std::max(2., days_[i] * scale);
        QColor color = i == 6 ? teal : QColor("#AEDFD3");
        if (hover_ == i) color = color.darker(113);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        if (days_[i]) p.drawRoundedRect(QRectF(x - bar / 2, base - h, bar, h), 4, 4);
        else {
            p.setPen(muted);
            p.drawText(QRectF(x - 8, base - 22, 16, 20), Qt::AlignCenter, "—");
        }
        p.setFont(chartFont(12, i == 6 ? QFont::DemiBold : QFont::Normal, true));
        p.setPen(i == 6 ? teal : muted);
        p.drawText(QRectF(x - column / 2., base + 7, column, 22), Qt::AlignCenter,
                   ending_.addDays(i - 6).toString("M/d"));
        if (days_[i] && (i == 6 || i == hover_)) {
            p.setFont(chartFont(11, QFont::DemiBold, true));
            p.setPen(teal);
            p.drawText(QRectF(x - 28, base - h - 20, 56, 17), Qt::AlignCenter, compact(days_[i]));
        }
    }
}

int WeekChart::indexAt(QPointF pos) const {
    if (std::none_of(days_.begin(), days_.end(), [](Millis value){ return value > 0; })) return -1;
    if (pos.x() < 32 || pos.x() >= width() - 4 || width() <= 36) return -1;
    return std::clamp(static_cast<int>((pos.x() - 32) * 7 / (width() - 36)), 0, 6);
}

void WeekChart::mouseMoveEvent(QMouseEvent* e) {
    const int i = indexAt(e->position());
    if (i != hover_) { hover_ = i; update(); }
    if (i < 0) { unsetCursor(); QToolTip::hideText(); return; }
    setCursor(Qt::PointingHandCursor);
    QToolTip::showText(e->globalPosition().toPoint(), ending_.addDays(i - 6).toString("M 月 d 日") +
        "  ·  " + (days_[i] ? duration(days_[i], true) : QString("暂无记录")), this);
}

void WeekChart::mousePressEvent(QMouseEvent* e) {
    const int i = indexAt(e->position());
    if (selected && i >= 0 && e->button() == Qt::LeftButton) selected(ending_.addDays(i - 6));
}

void WeekChart::leaveEvent(QEvent*) { hover_ = -1; QToolTip::hideText(); update(); }

AppBars::AppBars(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumHeight(184);
    setAccessibleName("使用时间排在前五位的应用");
}

void AppBars::setData(const Summary& stats) {
    items_.assign(stats.per_app_ms.begin(), stats.per_app_ms.end());
    std::stable_sort(items_.begin(), items_.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    if (items_.size() > 5) items_.resize(5);
    update();
}

void AppBars::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (items_.empty()) { hint(p, rect(), "所选日期暂无应用记录"); return; }
    const auto max = items_.front().second;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const auto& [id, value] = items_[i];
        const int y = i * height() / 5 + height() / 10;
        const auto c = appColor(id);
        const int label = std::clamp(static_cast<int>(width() * .41), 112, 176);
        const int right = width() - 75;
        p.setPen(Qt::NoPen);
        if (hover_ == i) {
            p.setBrush(QColor("#F3F8F7"));
            p.drawRoundedRect(QRect(0, y - 16, width(), 32), 6, 6);
        }
        p.setBrush(c);
        p.drawRoundedRect(QRectF(2, y - 5, 10, 10), 3, 3);
        p.setPen(ink);
        p.setFont(chartFont(13, QFont::Medium));
        p.drawText(QRect(21, y - 14, label - 28, 28), Qt::AlignLeft | Qt::AlignVCenter,
                   p.fontMetrics().elidedText(appName(id), Qt::ElideRight, label - 28));
        p.setPen(Qt::NoPen);
        p.setBrush(light);
        p.drawRoundedRect(QRectF(label, y - 4, right - label, 8), 4, 4);
        p.setBrush(c);
        p.drawRoundedRect(QRectF(label, y - 4, std::max(2., (right - label) * double(value) / max), 8), 4, 4);
        p.setPen(ink);
        p.setFont(chartFont(13, QFont::DemiBold, true));
        p.drawText(QRect(right + 3, y - 14, 70, 28), Qt::AlignRight | Qt::AlignVCenter, compact(value));
    }
}

int AppBars::indexAt(QPointF pos) const {
    const int index = static_cast<int>(pos.y() * 5 / height());
    return index >= 0 && index < static_cast<int>(items_.size()) ? index : -1;
}

void AppBars::mouseMoveEvent(QMouseEvent* e) {
    const auto i = indexAt(e->position());
    if (i != hover_) { hover_ = i; update(); }
    if (i < 0) { unsetCursor(); QToolTip::hideText(); return; }
    setCursor(Qt::PointingHandCursor);
    QToolTip::showText(e->globalPosition().toPoint(), text(items_[i].first).toHtmlEscaped() +
                       " · " + duration(items_[i].second, true), this);
}

void AppBars::mousePressEvent(QMouseEvent* e) {
    const auto i = indexAt(e->position());
    if (selected && i >= 0 && e->button() == Qt::LeftButton) {
        const auto id = items_[i].first;
        selected(id);
    }
}

void AppBars::leaveEvent(QEvent*) { hover_ = -1; QToolTip::hideText(); update(); }

} // namespace timetrace::ui
