/*
 * This file is part of romHEX14.
 * Copyright (C) 2026 Cristian Tabuyo <contact@romhex14.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QAbstractItemView>
#include <QItemSelectionModel>
#include <QPainter>
#include <QPainterPath>
#include <QStyledItemDelegate>

#include "theme.h"

// A cell of a map: a tile in the colour of its value.
class MapCellDelegate : public QStyledItemDelegate {
public:
    bool heatEnabled = true;
    bool ownColors   = false;      // cells bring their colour (difference views)
    QColor cellBg       = QColor(15, 22, 36);
    QColor cellText     = QColor(220, 230, 240);
    QColor cellModified = QColor(255, 200, 60);

    // Further data of a cell, used by views that show what has changed:
    enum { QuietRole = Qt::UserRole + 3,       // stands back behind the others
           DirectionRole = Qt::UserRole + 4 }; // of the change: 1 up, -1 down

    static QColor directionColor(int direction, bool solid)
    {
        return Theme::tone(direction < 0 ? Theme::Tone::Accent : Theme::Tone::Attention, solid);
    }

    explicit MapCellDelegate(QObject *p) : QStyledItemDelegate(p) {}

    void paint(QPainter *painter, const QStyleOptionViewItem &opt,
               const QModelIndex &idx) const override
    {
        if (!idx.data(Qt::UserRole).isValid()) return;      // no value at this place
        const bool modified = idx.data(Qt::UserRole + 1).toBool();
        const bool pending  = idx.data(Qt::UserRole + 2).toBool();
        const bool selected = (opt.state & QStyle::State_Selected) != 0;
        const QRectF tile   = QRectF(opt.rect).adjusted(1, 1, -1, -1);
        const QColor accent = AppConfig::instance().colors.uiAccent;

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        // ── 1. Tile in the colour of the value, lit from above ──
        QColor face = cellBg == Theme::surface()
            ? Theme::blend(Theme::isLight() ? QColor(Qt::black) : QColor(Qt::white), cellBg, 0.035) : cellBg;
        bool quiet = false;                     // nothing to see in this cell
        if (heatEnabled && !ownColors) face = Theme::heat(idx.data(Qt::UserRole).toDouble());
        else if (heatEnabled) {
            const QVariant own = idx.data(Qt::BackgroundRole);
            quiet = !own.isValid();
            if (!quiet) face = own.value<QBrush>().color();
        }
        const bool light = Theme::isLight();
        if (idx.data(QuietRole).toBool()) {
            quiet = true;
            face = Theme::blend(face, Theme::surface(), light ? 0.30 : 0.22);
        }
        QLinearGradient body(tile.topLeft(), tile.bottomLeft());
        body.setColorAt(0, Theme::blend(Qt::white, face, light ? 0.24 : 0.09));
        body.setColorAt(1, Theme::blend(Qt::black, face, light ? 0.025 : 0.08));
        painter->setPen(Qt::NoPen);
        painter->setBrush(Theme::blend(Qt::black, face, light ? 0.13 : 0.34));
        painter->drawRoundedRect(tile, 4, 4);
        painter->setBrush(body);
        painter->drawRoundedRect(tile.adjusted(0.5, 0.5, -0.5, -1), 3.6, 3.6);

        // ── 2. Selection: tinted cells inside one common outline ──
        if (selected) {
            QColor wash = accent;
            wash.setAlpha(light ? 36 : 70);
            painter->setBrush(wash);
            painter->drawRoundedRect(tile, 4, 4);
        }

        // ── 3. Value ──
        QFont f = opt.font;
        f.setStyleStrategy(QFont::PreferAntialias);
        f.setWeight(modified ? QFont::Bold : QFont::Medium);
        painter->setFont(f);
        painter->setPen(quiet ? Theme::faint() : modified && !heatEnabled ? cellModified : cellText);
        painter->drawText(opt.rect.adjusted(4, 0, -8, 0), Qt::AlignRight | Qt::AlignVCenter,
                          idx.data(Qt::DisplayRole).toString());

        // ── 4. A changed cell has a turned-over corner ──
        if (modified) {
            const qreal n = qMin(9.0, tile.height() * 0.36);
            QPainterPath shape, corner;
            shape.addRoundedRect(tile, 4, 4);
            corner.moveTo(tile.topLeft());
            corner.lineTo(tile.left() + n, tile.top());
            corner.lineTo(tile.left(), tile.top() + n);
            corner.closeSubpath();
            painter->fillPath(shape.intersected(corner), directionColor(idx.data(DirectionRole).toInt(), true));
        }

        if (const int direction = idx.data(DirectionRole).toInt()) {
            painter->setPen(QPen(directionColor(direction, false), 1.6));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(tile.adjusted(0.8, 0.8, -0.8, -0.8), 3.6, 3.6);
        }

        if (selected) {
            const auto *view = qobject_cast<const QAbstractItemView *>(opt.widget);
            const QItemSelectionModel *sel = view ? view->selectionModel() : nullptr;
            auto open = [&](int dr, int dc) {
                const QModelIndex n = idx.siblingAtRow(idx.row() + dr).siblingAtColumn(idx.column() + dc);
                return !sel || !n.isValid() || !sel->isSelected(n);
            };
            const QRectF o = QRectF(opt.rect).adjusted(1, 1, -1, -1);
            painter->setPen(QPen(Theme::tone(Theme::Tone::Accent), 2, Qt::SolidLine, Qt::RoundCap));
            const QRectF full(opt.rect);
            const bool top = open(-1, 0), bottom = open(1, 0), left = open(0, -1), right = open(0, 1);
            const qreal x1 = left ? o.left() : full.left(), x2 = right ? o.right() : full.right();
            const qreal y1 = top ? o.top() : full.top(), y2 = bottom ? o.bottom() : full.bottom();
            if (top)    painter->drawLine(QPointF(x1, o.top()), QPointF(x2, o.top()));
            if (bottom) painter->drawLine(QPointF(x1, o.bottom()), QPointF(x2, o.bottom()));
            if (left)   painter->drawLine(QPointF(o.left(), y1), QPointF(o.left(), y2));
            if (right)  painter->drawLine(QPointF(o.right(), y1), QPointF(o.right(), y2));
        }
        if (pending) {
            painter->setPen(QPen(Theme::tone(Theme::Tone::Attention), 2));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(tile.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        }
        painter->restore();
    }
};
