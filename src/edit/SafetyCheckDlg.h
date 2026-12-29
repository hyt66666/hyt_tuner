/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include "SafetyCheck.h"

class QLabel;
class QTableWidget;

// Shows the findings and lets the user maintain the limits.
class SafetyCheckDlg : public QDialog {
    Q_OBJECT
public:
    // With `beforeExport` the dialog asks whether to go on (exec() == Accepted).
    SafetyCheckDlg(const QByteArray &original, const QByteArray &tuned,
                   const QVector<MapInfo> &maps, ByteOrder bo,
                   const QVector<SafetyCheck::Finding> &extra, bool beforeExport,
                   QWidget *parent = nullptr);

    static QVector<SafetyCheck::Rule> storedRules();
    static bool needsAttention(const QVector<SafetyCheck::Finding> &findings);

private:
    void runCheck();
    void addRuleRow(const SafetyCheck::Rule &rule);
    QVector<SafetyCheck::Rule> editedRules(QString *problem) const;
    void saveRules();

    QByteArray       m_original, m_tuned;
    QVector<MapInfo> m_maps;
    ByteOrder        m_bo;
    QVector<SafetyCheck::Finding> m_extra;       // e.g. the checksum status

    QLabel       *m_headline  = nullptr;
    QTableWidget *m_findings  = nullptr;
    QTableWidget *m_rules     = nullptr;
    QLabel       *m_ruleError = nullptr;
};
