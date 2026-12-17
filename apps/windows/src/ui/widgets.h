#pragma once

#include "visuals.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QFrame>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace timetrace::ui {

inline QLabel* label(const QString& value, const QString& style = {}) {
    auto* widget = new QLabel(value);
    widget->setTextFormat(Qt::PlainText);
    widget->setObjectName(style);
    return widget;
}

inline QLabel* paragraph(const QString& value) {
    auto* widget = label(value, "muted");
    widget->setWordWrap(true);
    return widget;
}

inline QPushButton* button(const QString& value, const QString& style = {},
                           const QString& icon = {}) {
    auto* widget = new QPushButton(value);
    widget->setObjectName(style);
    widget->setCursor(Qt::PointingHandCursor);
    if (!icon.isEmpty()) {
        widget->setIcon(glyph(icon, style == "primary" ? QColor("#FFFFFF") : QColor("#47616E"), 17));
        widget->setIconSize(QSize(17, 17));
    }
    return widget;
}

inline QPushButton* arrow(const QString& direction, const QString& hint) {
    auto* item = button({}, "arrow", direction);
    item->setAccessibleName(hint);
    item->setToolTip(hint);
    item->setFixedSize(34, 34);
    return item;
}

inline QVBoxLayout* column(QWidget* widget = nullptr, int spacing = 14, int margin = 0) {
    auto* layout = new QVBoxLayout(widget);
    layout->setSpacing(spacing);
    layout->setContentsMargins(margin, margin, margin, margin);
    return layout;
}

inline QHBoxLayout* row(int spacing = 10) {
    auto* layout = new QHBoxLayout();
    layout->setSpacing(spacing);
    layout->setContentsMargins(0, 0, 0, 0);
    return layout;
}

inline QFrame* card(QBoxLayout* parent, int stretch = 0, int padding = 20, int spacing = 12) {
    auto* frame = new QFrame();
    frame->setObjectName("card");
    column(frame, spacing, padding);
    parent->addWidget(frame, stretch);
    return frame;
}

inline QVBoxLayout* contents(QWidget* frame) { return static_cast<QVBoxLayout*>(frame->layout()); }

inline QHBoxLayout* titleRow(QWidget* frame, const QString& title, const QString& note = {}) {
    auto* line = row();
    line->addWidget(label(title, "section"));
    if (!note.isEmpty()) line->addWidget(label(note, "caption"));
    line->addStretch();
    contents(frame)->addLayout(line);
    return line;
}

inline QWidget* page() {
    auto* widget = new QWidget();
    widget->setObjectName("page");
    column(widget, 16);
    return widget;
}

inline QFrame* separator() {
    auto* line = new QFrame();
    line->setObjectName("line");
    line->setFixedHeight(1);
    return line;
}

inline QTableWidget* table(const QStringList& headers) {
    auto* t = new QTableWidget(0, headers.size());
    t->setHorizontalHeaderLabels(headers);
    t->setShowGrid(false);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setWordWrap(false);
    t->setTextElideMode(Qt::ElideRight);
    t->verticalHeader()->hide();
    t->verticalHeader()->setDefaultSectionSize(43);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    t->horizontalHeader()->setMinimumSectionSize(64);
    t->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    t->setMinimumHeight(204);
    t->setFocusPolicy(Qt::StrongFocus);
    return t;
}

inline void item(QTableWidget* table, int row, int col, const QString& value,
                 const QString& hint = {}, const QColor& color = {}) {
    auto* cell = new QTableWidgetItem(value);
    cell->setToolTip((hint.isEmpty() ? value : hint).toHtmlEscaped());
    if (color.isValid()) cell->setForeground(color);
    table->setItem(row, col, cell);
}

inline void comboItem(QComboBox* combo, const QString& value, const QString& id) {
    combo->addItem(value, id);
    combo->setItemData(combo->count() - 1, id.toHtmlEscaped(), Qt::ToolTipRole);
}

} // namespace timetrace::ui
