/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "CombineVersionsDlg.h"
#include "checksummanager.h"
#include "project.h"
#include "uiwidgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

using versions::Mode;

CombineVersionsDlg::CombineVersionsDlg(const Project *project, QWidget *parent)
    : QDialog(parent), m_project(project)
{
    setWindowTitle(tr("Combine Versions"));
    resize(720, 540);
    auto *root = new QVBoxLayout(this);
    auto *form = new QFormLayout();
    root->addLayout(form);

    m_first = new QComboBox();
    m_second = new QComboBox();
    for (auto *box : {m_first, m_second}) {
        box->addItem(tr("Current (working)"), -1);
        for (int i = 0; i < project->versions.size(); ++i) {
            const QString &name = project->versions[i].name;
            box->addItem(name.isEmpty() ? tr("Version %1").arg(i + 1) : name, i);
        }
    }
    m_second->setCurrentIndex(m_second->count() - 1);
    form->addRow(tr("First version:"), m_first);
    form->addRow(tr("Second version:"), m_second);

    m_mode = new QComboBox();
    m_mode->addItem(tr("The changes of both together"), int(Mode::Together));
    m_mode->addItem(tr("The first, without the changes of the second"), int(Mode::OnlyFirst));
    m_mode->addItem(tr("Only what both have changed"), int(Mode::Common));
    form->addRow(tr("Result:"), m_mode);
    m_identical = new QCheckBox(tr("Only count values that are the same in both"));
    form->addRow(QString(), m_identical);
    m_prefer = new QComboBox();
    m_prefer->addItem(tr("Take the first version"), false);
    m_prefer->addItem(tr("Take the second version"), true);
    m_preferLabel = new QLabel(tr("Changed differently:"));
    form->addRow(m_preferLabel, m_prefer);

    m_help = new QLabel(tr("Changes are counted from the original data of this project."));
    m_help->setStyleSheet(Theme::css(QStringLiteral("color:%1;").arg(Theme::textMuted())));
    m_help->setWordWrap(true);
    root->addWidget(m_help);

    m_table = new QTableWidget(0, 3);
    m_table->setHorizontalHeaderLabels({tr("Map"), tr("Changed bytes"), tr("Changed differently")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setMinimumSectionSize(120);
    root->addWidget(m_table, 1);
    m_summary = new QLabel();
    m_summary->setWordWrap(true);
    root->addWidget(m_summary);

    auto *save = new QFormLayout();
    m_name = new QLineEdit(tr("Combined"));
    save->addRow(tr("Save as version:"), m_name);
    m_use = new QCheckBox(tr("Continue working with the result"));
    save->addRow(QString(), m_use);
    root->addLayout(save);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_ok = buttons->addButton(tr("Combine"), QDialogButtonBox::AcceptRole);
    m_ok->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    for (auto *box : {m_first, m_second, m_mode, m_prefer})
        connect(box, &QComboBox::currentIndexChanged, this, &CombineVersionsDlg::refresh);
    connect(m_identical, &QCheckBox::toggled, this, &CombineVersionsDlg::refresh);
    connect(m_name, &QLineEdit::textChanged, this, [this] {
        m_ok->setEnabled(m_result.changed && !versionName().isEmpty());
    });
    refresh();
}

QString CombineVersionsDlg::versionName() const { return m_name->text().trimmed(); }
bool CombineVersionsDlg::useNow() const { return m_use->isChecked(); }

QByteArray CombineVersionsDlg::side(const QComboBox *box) const
{
    const int i = box->currentData().toInt();
    return i < 0 ? m_project->currentData : m_project->versions[i].data;
}

void CombineVersionsDlg::refresh()
{
    const auto mode = Mode(m_mode->currentData().toInt());
    m_identical->setVisible(mode != Mode::Together);
    m_prefer->setVisible(mode != Mode::OnlyFirst);
    m_preferLabel->setVisible(mode != Mode::OnlyFirst);

    const QVector<MapInfo> maps = m_project->maps + m_project->autoDetectedMaps;
    m_result = versions::combine(m_project->originalData, side(m_first), side(m_second), maps, mode,
                                 mode != Mode::Together && m_identical->isChecked(),
                                 m_prefer->currentData().toBool());
    m_table->setRowCount(0);
    QStringList notes;
    if (m_result.data.isEmpty()) {
        m_summary->setText(tr("These versions do not have the size of the original data."));
        m_ok->setEnabled(false);
        return;
    }

    // Checksums of two versions always disagree; they are calculated afresh.
    const QByteArray raw = m_result.data;
    if (m_result.changed) {
        auto *manager = ChecksumManager::instance();
        const ChecksumDllInfo dll = manager->autoDetect(raw, m_project->ecuType);
        QString message;
        if (dll.devNum && manager->verify(raw, dll, message) == ChecksumResult::Mismatch) {
            QByteArray fixed = raw;
            if (manager->correct(fixed, dll, message) == ChecksumResult::OK && fixed.size() == raw.size()) {
                m_result.data = fixed;
                notes << tr("The checksum has been corrected.");
            } else {
                notes << tr("The checksum is not valid and could not be corrected.");
            }
        }
    }
    const auto recalculated = [&](int from, int n) { return raw.mid(from, n) != m_result.data.mid(from, n); };
    m_result.conflicts.removeIf([&](const versions::Conflict &c) { return recalculated(c.offset, int(c.first.size())); });

    // What changed, by map; the smallest map containing a byte gets it.
    QVector<int> owner(raw.size(), -1);
    for (int i = 0; i < maps.size(); ++i) {
        const int start = int(maps[i].cellDataStart()), n = maps[i].cellDataLength();
        for (int a = qMax(0, start); a < qMin<qint64>(raw.size(), qint64(start) + n); ++a)
            if (owner[a] < 0 || maps[owner[a]].cellDataLength() > n) owner[a] = i;
    }
    QMap<int, QPair<int, int>> rows;                    // owner -> changed, conflicts
    for (int a = 0; a < raw.size(); ++a)
        if (raw[a] != m_project->originalData[a] && raw[a] == m_result.data[a]) ++rows[owner[a]].first;
    for (const auto &c : std::as_const(m_result.conflicts)) ++rows[owner[c.offset]].second;
    m_table->setRowCount(int(rows.size()));
    int r = 0;
    for (auto it = rows.cbegin(); it != rows.cend(); ++it, ++r) {
        const auto number = [](int n) { return n ? QString::number(n) : QString(); };
        m_table->setItem(r, 0, new QTableWidgetItem(it.key() < 0 ? tr("(outside the known maps)") : maps[it.key()].name));
        m_table->setItem(r, 1, new QTableWidgetItem(number(it.value().first)));
        m_table->setItem(r, 2, new QTableWidgetItem(number(it.value().second)));
    }

    if (!m_result.changed) notes.prepend(tr("The result is the same as the original data."));
    else if (!m_result.conflicts.isEmpty())
        notes.prepend(tr("%1 values were changed differently by the two versions. Check these maps.")
                          .arg(m_result.conflicts.size()));
    m_summary->setText(notes.join(QLatin1Char(' ')));
    m_ok->setEnabled(m_result.changed && !versionName().isEmpty());
}
