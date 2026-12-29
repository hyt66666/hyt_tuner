/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include "ChangeTransfer.h"

class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;
class Project;

// Pick a target (open project or ROM file), review every map, transfer.
// The caller writes patches() into targetProject(), or into a new project
// built from targetFile()/targetRom() when targetProject() is null.
class ChangeTransferDlg : public QDialog {
    Q_OBJECT
public:
    ChangeTransferDlg(const Project *source, const QVector<Project *> &targets,
                      QWidget *parent = nullptr);

    Project   *targetProject() const;
    QString    targetFile() const { return m_file; }
    QByteArray targetRom() const  { return m_target.stock; }
    QVector<MapInfo> targetMaps() const;      // located maps, for a new project
    mapgrid::Patches patches() const;         // ticked maps only
    int selectedCount() const;

private:
    void openFile();
    void locate();
    void fill();
    void updatePreview();
    void updateSummary();

    ChangeTransfer::Side          m_source, m_target;
    QVector<Project *>            m_targets;
    QVector<ChangeTransfer::Item> m_items;
    QString m_file;
    bool    m_filling = false;

    QComboBox    *m_targetBox = nullptr;
    QComboBox    *m_mode      = nullptr;
    QTableWidget *m_table     = nullptr;
    QTableWidget *m_preview   = nullptr;
    QLabel       *m_caption   = nullptr;
    QLabel       *m_summary   = nullptr;
    QPushButton  *m_apply     = nullptr;
};
