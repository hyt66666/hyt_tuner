/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "SafetyCheckDlg.h"
#include "appconstants.h"
#include "uiwidgets.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {
const QString kRulesKey = QStringLiteral("safety/rules");
using Severity = SafetyCheck::Severity;
}

SafetyCheckDlg::SafetyCheckDlg(const QByteArray &original, const QByteArray &tuned,
                               const QVector<MapInfo> &maps, ByteOrder bo,
                               const QVector<SafetyCheck::Finding> &extra, bool beforeExport,
                               QWidget *parent)
    : QDialog(parent), m_original(original), m_tuned(tuned), m_maps(maps), m_bo(bo), m_extra(extra)
{
    setWindowTitle(tr("Check before flashing"));
    resize(860, 520);
    auto *root = new QVBoxLayout(this);
    m_headline = new QLabel();
    m_headline->setWordWrap(true);
    root->addWidget(m_headline);

    auto *tabs = new QTabWidget();
    root->addWidget(tabs, 1);

    m_findings = new QTableWidget(0, 4);
    m_findings->setHorizontalHeaderLabels({tr("Severity"), tr("Map"), tr("Cell"), tr("Finding")});
    m_findings->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_findings->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_findings->verticalHeader()->setVisible(false);
    m_findings->horizontalHeader()->setMinimumSectionSize(84);     // header text is styled wider than measured
    m_findings->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_findings->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_findings->setWordWrap(true);
    tabs->addTab(m_findings, tr("Findings"));

    auto *rulePage = new QWidget();
    auto *ruleLay = new QVBoxLayout(rulePage);
    auto *hint = new QLabel(tr("Limits for maps whose name matches; * stands for any text. Empty "
                               "fields are not checked. They apply to every project."));
    hint->setWordWrap(true);
    ruleLay->addWidget(hint);
    m_rules = new QTableWidget(0, 4);
    m_rules->setObjectName(QStringLiteral("safetyRules"));
    m_rules->setHorizontalHeaderLabels({tr("Map name"), tr("Lowest value"), tr("Highest value"),
                                        tr("Largest change in %")});
    m_rules->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_rules->verticalHeader()->setVisible(false);
    ruleLay->addWidget(m_rules, 1);
    m_ruleError = new QLabel();
    m_ruleError->setStyleSheet(Theme::css(QStringLiteral("color:%1;").arg(QLatin1String(Theme::danger))));
    ruleLay->addWidget(m_ruleError);
    auto *ruleButtons = new QHBoxLayout();
    auto *add = new QPushButton(tr("Add limit"));
    auto *remove = new QPushButton(tr("Remove"));
    auto *save = new QPushButton(tr("Save and check again"));
    ruleButtons->addWidget(add);
    ruleButtons->addWidget(remove);
    ruleButtons->addStretch(1);
    ruleButtons->addWidget(save);
    ruleLay->addLayout(ruleButtons);
    tabs->addTab(rulePage, tr("My limits"));
    for (const auto &r : storedRules()) addRuleRow(r);

    connect(add, &QPushButton::clicked, this, [this] {
        addRuleRow({});
        m_rules->setCurrentCell(m_rules->rowCount() - 1, 0);
        m_rules->editItem(m_rules->item(m_rules->rowCount() - 1, 0));
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        if (m_rules->currentRow() >= 0) m_rules->removeRow(m_rules->currentRow());
    });
    connect(save, &QPushButton::clicked, this, [this, tabs] {
        saveRules();
        if (m_ruleError->text().isEmpty()) tabs->setCurrentIndex(0);
    });

    auto *buttons = new QDialogButtonBox();
    if (beforeExport) {
        // Stopping is the default; going on takes a deliberate click.
        auto *go = buttons->addButton(tr("Export anyway"), QDialogButtonBox::AcceptRole);
        go->setAutoDefault(false);
        auto *stop = buttons->addButton(QDialogButtonBox::Cancel);
        stop->setDefault(true);
    } else {
        buttons->addButton(QDialogButtonBox::Close);
    }
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
    runCheck();
}

QVector<SafetyCheck::Rule> SafetyCheckDlg::storedRules()
{
    const QByteArray json = rx14::appSettings().value(kRulesKey).toByteArray();
    return SafetyCheck::rulesFromJson(QJsonDocument::fromJson(json).array());
}

bool SafetyCheckDlg::needsAttention(const QVector<SafetyCheck::Finding> &findings)
{
    for (const auto &f : findings)
        if (f.severity != Severity::Info) return true;
    return false;
}

void SafetyCheckDlg::addRuleRow(const SafetyCheck::Rule &r)
{
    const int row = m_rules->rowCount();
    m_rules->insertRow(row);
    auto number = [](bool has, double v) { return has ? QString::number(v, 'g', 10) : QString(); };
    const QString text[] = {r.name, number(r.hasMin, r.min), number(r.hasMax, r.max),
                            number(r.hasChange, r.change)};
    for (int c = 0; c < 4; ++c) m_rules->setItem(row, c, new QTableWidgetItem(text[c]));
}

QVector<SafetyCheck::Rule> SafetyCheckDlg::editedRules(QString *problem) const
{
    QVector<SafetyCheck::Rule> rules;
    for (int row = 0; row < m_rules->rowCount(); ++row) {
        auto text = [&](int c) {
            const auto *item = m_rules->item(row, c);
            return item ? item->text().trimmed() : QString();
        };
        SafetyCheck::Rule r;
        r.name = text(0);
        auto read = [&](int c, bool &has, double &value) {
            if (text(c).isEmpty()) return;
            value = text(c).toDouble(&has);
            if (!has) *problem = tr("Row %1: \"%2\" is not a number").arg(row + 1).arg(text(c));
        };
        read(1, r.hasMin, r.min);
        read(2, r.hasMax, r.max);
        read(3, r.hasChange, r.change);
        const bool any = r.hasMin || r.hasMax || r.hasChange;
        if (r.name.isEmpty() && !any && problem->isEmpty()) continue;     // blank row
        if (r.name.isEmpty()) *problem = tr("Row %1: the map name is missing").arg(row + 1);
        else if (!any && problem->isEmpty())
            *problem = tr("Row %1: enter at least one limit").arg(row + 1);
        rules.append(r);
    }
    return rules;
}

void SafetyCheckDlg::saveRules()
{
    QString problem;
    const auto rules = editedRules(&problem);
    m_ruleError->setText(problem);
    if (!problem.isEmpty()) return;
    rx14::appSettings().setValue(
        kRulesKey, QJsonDocument(SafetyCheck::rulesToJson(rules)).toJson(QJsonDocument::Compact));
    runCheck();
}

void SafetyCheckDlg::runCheck()
{
    auto findings = SafetyCheck::run(m_original, m_tuned, m_maps, m_bo, storedRules());
    findings += m_extra;
    SafetyCheck::sort(findings);

    int errors = 0, warnings = 0;
    m_findings->setRowCount(int(findings.size()));
    for (int i = 0; i < findings.size(); ++i) {
        const auto &f = findings[i];
        QString level;
        QColor color;
        switch (f.severity) {
        case Severity::Error:   level = tr("Error");   color = Theme::color(QColor(QLatin1String(Theme::danger)));  ++errors; break;
        case Severity::Warning: level = tr("Warning"); color = Theme::color(QColor(QLatin1String(Theme::warning))); ++warnings; break;
        case Severity::Info:    level = tr("Note");    color = Theme::color(QColor(QLatin1String(Theme::info)));    break;
        }
        const QString cell = f.row < 0 ? QString()
            : tr("row %1, col %2").arg(f.row + 1).arg(f.col + 1);
        const QString text[] = {level, f.map, cell, f.text};
        for (int c = 0; c < 4; ++c) {
            auto *item = new QTableWidgetItem(text[c]);
            item->setToolTip(text[c]);
            if (c == 0) item->setForeground(color);
            m_findings->setItem(i, c, item);
        }
    }
    m_findings->resizeRowsToContents();
    if (errors || warnings)
        m_headline->setText(tr("%1 errors and %2 warnings. Look at them before you flash this ROM.")
                                .arg(errors).arg(warnings));
    else
        m_headline->setText(tr("Nothing suspicious found. That does not prove the tune is safe — "
                               "the check only knows typical slips and your own limits."));
    m_headline->setStyleSheet(Theme::css(QStringLiteral("font-weight:600; color:%1;").arg(QLatin1String(
        errors ? Theme::danger : warnings ? Theme::warning : Theme::success))));
}
