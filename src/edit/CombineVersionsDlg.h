/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include "VersionCombine.h"

class Project;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

// Makes a new version out of the changes in two others.  Nothing is written
// here: the caller stores data() under versionName().
class CombineVersionsDlg : public QDialog {
    Q_OBJECT
public:
    explicit CombineVersionsDlg(const Project *project, QWidget *parent = nullptr);

    QByteArray data() const { return m_result.data; }
    QString versionName() const;
    bool useNow() const;            // also make it the data being edited

private:
    QByteArray side(const QComboBox *box) const;
    void refresh();

    const Project     *m_project;
    versions::Combined m_result;
    QComboBox    *m_first = nullptr, *m_second = nullptr, *m_mode = nullptr, *m_prefer = nullptr;
    QCheckBox    *m_identical = nullptr, *m_use = nullptr;
    QLabel       *m_help = nullptr, *m_preferLabel = nullptr, *m_summary = nullptr;
    QTableWidget *m_table = nullptr;
    QLineEdit    *m_name = nullptr;
    QPushButton  *m_ok = nullptr;
};
