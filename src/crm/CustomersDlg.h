/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include "CustomerStore.h"

class QFormLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTreeWidget;
class Project;

// Customer list on the left, details on the right.  Every change is saved when
// the selection changes or the window closes.
class CustomersDlg : public QDialog {
    Q_OBJECT
public:
    // `project` (may be null) is the one the two transfer buttons work with.
    CustomersDlg(CustomerStore &store, Project *project, QWidget *parent = nullptr);
    static CustomerStore::ProjectInfo infoOf(const Project &project);

signals:
    void openProjectRequested(const QString &path);

public slots:
    void done(int result) override;

private:
    QLineEdit *customerField(QFormLayout *form, const QString &label,
                             QString CustomerStore::Customer::*field);
    QLineEdit *vehicleField(QFormLayout *form, const QString &label,
                            QString CustomerStore::Vehicle::*field);
    void rebuildTree(const CustomerStore::Ref &select);
    void refreshTitles();
    void showCurrent();
    CustomerStore::Ref current() const;
    bool saveNow();
    void applyToProject();
    void removeCurrent();

    CustomerStore &m_store;
    Project       *m_project = nullptr;
    bool m_loading = false, m_dirty = false;

    struct CustomerEdit { QLineEdit *edit; QString CustomerStore::Customer::*field; };
    struct VehicleEdit  { QLineEdit *edit; QString CustomerStore::Vehicle::*field; };
    QVector<CustomerEdit> m_customerEdits;
    QVector<VehicleEdit>  m_vehicleEdits;

    QLineEdit      *m_search = nullptr;
    QTreeWidget    *m_tree = nullptr;
    QStackedWidget *m_pages = nullptr;
    QPlainTextEdit *m_customerNotes = nullptr;
    QPlainTextEdit *m_vehicleNotes = nullptr;
    QSpinBox       *m_year = nullptr;
    QListWidget    *m_projects = nullptr;
    QPushButton    *m_newVehicle = nullptr;
    QPushButton    *m_delete = nullptr;
    QPushButton    *m_apply = nullptr;
};
