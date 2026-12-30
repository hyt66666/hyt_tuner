/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include <QPointer>
#include <functional>
#include "BytePattern.h"

class Project;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QTableWidget;

// Looks for bytes or text in the ROM.  Stays open next to the hex view; the
// search always runs on the project's current bytes.
class ByteSearchDlg : public QDialog {
    Q_OBJECT
public:
    // `cursor` tells where the hex view is, for Next and Previous.
    ByteSearchDlg(Project *project, std::function<int()> cursor, QWidget *parent = nullptr);

signals:
    void goToRequested(uint32_t address);

private:
    bool parse(BytePattern &pattern);
    void findAll();
    void step(bool forward);
    QByteArray rom() const;

    QPointer<Project>     m_project;
    std::function<int()>  m_cursor;
    QLineEdit    *m_text     = nullptr;
    QComboBox    *m_kind     = nullptr;
    QCheckBox    *m_case     = nullptr;
    QCheckBox    *m_original = nullptr;
    QLabel       *m_status   = nullptr;
    QTableWidget *m_table    = nullptr;
};
