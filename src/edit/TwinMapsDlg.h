/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include "TwinMaps.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QTableWidget;

// Lists the copies of one map and carries its edits over to the ticked ones.
// Nothing is written here: the caller applies patches() and adds newMaps().
class TwinMapsDlg : public QDialog {
    Q_OBJECT
public:
    TwinMapsDlg(const QByteArray &original, const QByteArray &current, const MapInfo &reference,
                const QVector<MapInfo> &maps, ByteOrder order, QWidget *parent = nullptr);

    mapgrid::Patches patches() const;
    QVector<MapInfo> newMaps() const;

signals:
    void goToRequested(uint32_t address);

private:
    void search();
    void refresh();
    bool ticked(int row) const;

    QByteArray             m_original, m_current;
    MapInfo                m_reference;
    QVector<MapInfo>       m_maps;
    ByteOrder              m_order;
    QVector<twins::Twin>     m_twins;
    QVector<twins::Transfer> m_transfers;
    QDoubleSpinBox *m_tolerance = nullptr;
    QComboBox      *m_mode      = nullptr;
    QCheckBox      *m_add       = nullptr;
    QTableWidget   *m_table     = nullptr;
    QLabel         *m_summary   = nullptr;
    QPushButton    *m_apply     = nullptr;
};
