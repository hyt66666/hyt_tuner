/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QPainter>
#include <QStyledItemDelegate>

// The application stylesheet styles QTableWidget::item, and Qt then ignores the
// background set on a single cell.  This delegate paints it first.
class CellColorDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const QVariant bg = index.data(Qt::BackgroundRole);
        if (bg.canConvert<QBrush>() && !(option.state & QStyle::State_Selected))
            p->fillRect(option.rect, bg.value<QBrush>());
        QStyledItemDelegate::paint(p, option, index);
    }
};
