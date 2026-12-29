/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include "MapOverlay.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGridLayout;
class QLabel;
class QTableWidget;

namespace datalog {

// Shows a datalog on top of a map.  Works on copies, so it can stay open while
// the project is edited; it never writes to the ROM.
class MapOverlayDlg : public QDialog {
    Q_OBJECT
public:
    MapOverlayDlg(const QByteArray &rom, ByteOrder bo, const QVector<MapInfo> &maps,
                  const MapInfo *initial, QWidget *parent = nullptr);
    bool openLog(const QString &path, QString *err);

    // Maps whose breakpoints are known; only these can be overlaid.
    static QVector<MapInfo> usableMaps(const QByteArray &rom, ByteOrder bo,
                                       const QVector<MapInfo> &maps);

signals:
    void browseRequested();

private:
    enum class Show { Hits, Mean, Min, Max, MinusMap, PercentOfMap };
    struct Entry { QString label; QString unit; QVector<int> columns; Signal signal = Signal::Unknown; };
    struct Row { QComboBox *box = nullptr; QDoubleSpinBox *factor = nullptr; QLabel *label = nullptr; };

    Row  addRow(QGridLayout *grid, int row, const QString &title);
    void fillChannels();
    void mapChanged();
    void select(Row &row, Signal signal);
    void updateFactor(Row &row, const QString &mapUnit);
    MapOverlay::Channel channel(const Row &row) const;
    void refresh();
    const MapInfo &map() const;

    QByteArray       m_rom;
    ByteOrder        m_bo;
    QVector<MapInfo> m_maps;
    LogTable         m_log;
    EcuFamily        m_family = EcuFamily::Unknown;
    QVector<Pull>    m_pulls;
    QVector<Entry>   m_entries;
    bool             m_loading = false;

    QLabel       *m_file  = nullptr;
    QComboBox    *m_map   = nullptr;
    Row           m_x, m_y, m_z;
    QComboBox    *m_show  = nullptr;
    QCheckBox    *m_wot   = nullptr;
    QTableWidget *m_table = nullptr;
    QLabel       *m_status = nullptr;
};

} // namespace datalog
