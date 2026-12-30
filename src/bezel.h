/*
 * This file is part of romHEX14.
 * Copyright (C) 2026 Cristian Tabuyo <contact@romhex14.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QFrame>
#include <QToolBar>
#include <QTreeWidget>

class QHBoxLayout;
class QPainter;
class QTableWidget;

// Surfaces with depth. Style sheets can not draw a soft shadow, so everything
// that stands out from the window is painted here, in one way.
namespace UI {

// A panel lying on the window: soft shadow, light from above, thin edge.
// `r` is the panel itself; the shadow needs about 3 px more on each side.
void paintRaised(QPainter &p, const QRectF &r, qreal radius, bool strong = false);
// The opposite: a groove in which something raised can move.
void paintSunken(QPainter &p, const QRectF &r, qreal radius);

// Tool bar whose buttons lie on raised groups; a separator starts a new one.
class GroupedToolBar : public QToolBar {
public:
    explicit GroupedToolBar(const QString &title, QWidget *parent = nullptr);
protected:
    void paintEvent(QPaintEvent *) override;
};

// A few related buttons and fields on one raised surface.
class ControlGroup : public QWidget {
public:
    explicit ControlGroup(QWidget *parent = nullptr);
    void add(QWidget *w);
    void addDivider();
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QHBoxLayout *m_row;
};

// Choices of which one is active: the active button is raised in a groove.
class SegmentBox : public QFrame {
public:
    explicit SegmentBox(QWidget *parent = nullptr);
    void add(QWidget *button);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QHBoxLayout *m_row;
};

// Page that shows a table on a raised card which is only as big as the table.
class TableCard : public QWidget {
public:
    explicit TableCard(QTableWidget *table, QWidget *parent = nullptr);
    void fit();                       // after the size of rows or columns changed
    // Names of the axes for the corner between the headers.
    void setAxes(const QString &x, const QString &y);
protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override { fit(); }
private:
    QTableWidget *m_table;
    class Corner *m_corner;
};

// The colours of a map with the values they stand for.
class HeatLegend : public QWidget {
public:
    explicit HeatLegend(QWidget *parent = nullptr);
    void setRange(const QString &low, const QString &high);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QString m_low, m_high;
};

// Tree with rounded rows under the mouse and for the selection.
class SoftTree : public QTreeWidget {
public:
    explicit SoftTree(QWidget *parent = nullptr);
    bool isFitting() const { return m_fitting; }     // the tree itself sets a width
    // Name and address fill the panel, unless the name was given a width by hand.
    void fit(const QTreeWidgetItem *widestAddress = nullptr);
protected:
    void resizeEvent(QResizeEvent *e) override;
    void drawRow(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override;
    void initViewItemOption(QStyleOptionViewItem *option) const override;
private:
    bool m_fitting = false;
};

} // namespace UI
