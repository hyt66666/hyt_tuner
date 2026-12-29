/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include "DefLibrary.h"

class Project;
class QLabel;
class QPushButton;
class QTableWidget;

// Lists what the definition library holds and lets the user fill it.
class DefLibraryDlg : public QDialog {
    Q_OBJECT
public:
    // `project` (may be null) is the one that can be added or compared.
    DefLibraryDlg(DefLibrary &library, Project *project, QWidget *parent = nullptr);
    // The user closed the window to compare the open project.
    bool compareRequested() const { return m_compare; }

private:
    void refresh();
    void addProject();
    void addFiles();
    void addSavedProjects();
    void addFrom(const QStringList &files);
    void removeSelected();
    QStringList selectedIds() const;

    DefLibrary   &m_library;
    Project      *m_project = nullptr;
    bool          m_compare = false;
    QTableWidget *m_table   = nullptr;
    QLabel       *m_summary = nullptr;
    QPushButton  *m_remove  = nullptr;
    QPushButton  *m_compareButton = nullptr;
};
