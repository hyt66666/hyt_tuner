/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include "MapPurpose.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;

// Turns a guess into a definition: the user picks the purpose and checks name,
// units and scaling while seeing what the numbers become.
class MapPurposeDlg : public QDialog {
    Q_OBJECT
public:
    MapPurposeDlg(const QByteArray &rom, const MapInfo &map, ByteOrder order,
                  const MapPurpose::Guess &guess, const QStringList &usedNames, QWidget *parent = nullptr);
    MapInfo result() const;

private:
    struct Row {                         // one physical quantity
        QLineEdit      *name = nullptr;  // null for the values
        QLineEdit      *unit = nullptr;
        QDoubleSpinBox *factor = nullptr, *offset = nullptr;
        QLabel         *preview = nullptr;
    };
    void choose(int index);
    void setScale(Row &row, const MapPurpose::Scale &scale);
    void updatePreview();

    QByteArray        m_rom;
    MapInfo           m_map;
    ByteOrder         m_order;
    MapPurpose::Guess m_guess;
    QStringList       m_used;
    QComboBox        *m_purpose = nullptr;
    QLineEdit        *m_name = nullptr;
    QCheckBox        *m_signed = nullptr;
    Row               m_cells, m_x, m_y;
};
