/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include "DefLibrary.h"

class DefMatchModel;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSortFilterProxyModel;
class QTableView;

// Shows which maps of the library were found in a ROM and lets the user pick.
// Matches with a safe address and all of the same software version are ticked
// from the start.
class DefMatchDlg : public QDialog {
    Q_OBJECT
public:
    // `known`: how many further matches the project already defines.
    DefMatchDlg(const QString &romName, const DefLibrary::MatchResult &result, int known,
                QWidget *parent = nullptr);
    QVector<DefLibrary::Match> chosen() const;

private:
    void updateSummary();

    DefMatchModel         *m_model = nullptr;
    QSortFilterProxyModel *m_proxy = nullptr;
    QTableView  *m_table   = nullptr;
    QLineEdit   *m_search  = nullptr;
    QComboBox   *m_show    = nullptr;
    QPushButton *m_apply   = nullptr;
};
