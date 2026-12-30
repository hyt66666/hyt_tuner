/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QWidget>

#include "romdata.h"

class QBoxLayout;
class QComboBox;
class QLabel;
class QTableWidget;
class QToolButton;
namespace UI { class HeatLegend; class TableCard; }

// Two states of a ROM and the maps that are different in them.
struct MapComparison {
    QByteArray       before, after;
    QString          leftTitle, rightTitle;      // "Before", "After"
    QString          leftNote, rightNote;        // which versions these are
    QVector<MapInfo> maps;
    int              current = 0;
    ByteOrder        order = ByteOrder::BigEndian;
};

// The same map twice, before and after a change. Both sides share one colour
// scale, scroll together and mark the same cells.
class MapCompareView : public QWidget {
    Q_OBJECT
public:
    explicit MapCompareView(QWidget *parent = nullptr);
    void setComparison(const MapComparison &c);
    void showMap(int index);
    int  currentMap() const { return m_c.current; }
    const MapComparison &comparison() const { return m_c; }

signals:
    void mapShown(const MapInfo &map);           // chosen here, not by setComparison()
    void openRequested(const MapInfo &map);

protected:
    void resizeEvent(QResizeEvent *) override { arrange(); }
    void showEvent(QShowEvent *) override { arrange(); }
    void changeEvent(QEvent *e) override;

private:
    struct Side {
        QWidget       *box;
        QLabel        *title, *note;
        QTableWidget  *table;
        UI::TableCard *card;
    };
    Side makeSide(QBoxLayout *into);
    void retranslate();
    void fill();
    void arrange();                              // side by side or one above the other, text size
    void setTextSize(int points);
    QSize tableSize(int points) const;           // that both sides need
    void describeCell(int row, int column);
    void choose(int index);

    MapComparison m_c;
    Side          m_side[2];
    QBoxLayout   *m_sides;
    QComboBox    *m_pick;
    QToolButton  *m_previous, *m_next, *m_onlyChanges, *m_open;
    QLabel       *m_summary, *m_cell, *m_empty;
    QWidget      *m_content, *m_bar;
    UI::HeatLegend *m_legend;
    int           m_firstRow = -1, m_firstColumn = -1;
    int           m_points = 0, m_longest = 1, m_longestX = 1, m_longestY = 1;
    bool          m_syncing = false;
};
