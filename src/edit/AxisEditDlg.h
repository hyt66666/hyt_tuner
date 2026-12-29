/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include "AxisEdit.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;

// Edits the breakpoints of a map and previews the interpolated cells.
// The caller applies patches() after exec().
class AxisEditDlg : public QDialog {
    Q_OBJECT
public:
    AxisEditDlg(const QByteArray &rom, ByteOrder bo, const QVector<MapInfo> &projectMaps,
                const MapInfo &map, QWidget *parent = nullptr);
    const mapgrid::Patches &patches() const { return m_result.patches; }

private:
    AxisEdit::Which which() const;
    void loadAxis();
    void refresh();
    void setNewValues(const QVector<double> &values);

    QByteArray       m_rom;
    ByteOrder        m_bo;
    QVector<MapInfo> m_projectMaps;
    MapInfo          m_map;
    QVector<double>  m_old;
    AxisEdit::Result m_result;
    bool             m_loading = false;

    QComboBox    *m_axis      = nullptr;
    QTableWidget *m_points    = nullptr;
    QCheckBox    *m_keepShape = nullptr;
    QTableWidget *m_preview   = nullptr;
    QLabel       *m_shared    = nullptr;
    QLabel       *m_status    = nullptr;
    QPushButton  *m_even      = nullptr;
    QPushButton  *m_reset     = nullptr;
    QPushButton  *m_apply     = nullptr;
};
