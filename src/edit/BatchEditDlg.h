/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include "BatchEdit.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

// One operation over one or more maps with a live before/after preview.
// Nothing is written here: the caller applies patches() after exec().
class BatchEditDlg : public QDialog {
    Q_OBJECT
public:
    // `cells` (native col,row) restricts the edit and is only used with one map.
    BatchEditDlg(const QByteArray &rom, const QByteArray &original, ByteOrder bo,
                 const QVector<MapInfo> &maps, const QVector<QPoint> &cells = {},
                 QWidget *parent = nullptr);

    void setOperation(BatchEdit::Op op);
    const QVector<BatchEdit::Result> &results() const { return m_results; }
    mapgrid::Patches patches() const;

protected:
    void accept() override;

private:
    BatchEdit::Request request() const;
    void refresh();

    QByteArray       m_rom, m_original;
    ByteOrder        m_bo;
    QVector<MapInfo> m_maps;
    QVector<QPoint>  m_cells;
    QVector<BatchEdit::Result> m_results;

    QComboBox      *m_op      = nullptr;
    QDoubleSpinBox *m_value   = nullptr;
    QLineEdit      *m_formula = nullptr;
    QLabel         *m_help    = nullptr;
    QCheckBox      *m_useMin  = nullptr;
    QCheckBox      *m_useMax  = nullptr;
    QDoubleSpinBox *m_min     = nullptr;
    QDoubleSpinBox *m_max     = nullptr;
    QTableWidget   *m_table   = nullptr;
    QLabel         *m_summary = nullptr;
    QPushButton    *m_apply   = nullptr;
};
