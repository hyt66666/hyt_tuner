/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "TwinMapsDlg.h"
#include "uiwidgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QTableWidget>
#include <QVBoxLayout>

TwinMapsDlg::TwinMapsDlg(const QByteArray &original, const QByteArray &current, const MapInfo &reference,
                         const QVector<MapInfo> &maps, ByteOrder order, QWidget *parent)
    : QDialog(parent), m_original(original), m_current(current), m_reference(reference), m_maps(maps),
      m_order(order)
{
    setWindowTitle(tr("Copies of %1").arg(reference.name));
    resize(760, 480);
    auto *root = new QVBoxLayout(this);

    auto *help = new QLabel(tr("ECUs often hold the same map several times. An edit only works if it is made in the "
                               "copy the ECU really uses, so it is usually made in all of them."));
    help->setWordWrap(true);
    help->setStyleSheet(Theme::css(QStringLiteral("color:%1;").arg(Theme::textMuted())));
    root->addWidget(help);

    m_tolerance = new QDoubleSpinBox();
    m_tolerance->setRange(0, 25);
    m_tolerance->setDecimals(1);
    m_tolerance->setSuffix(QStringLiteral(" %"));
    m_tolerance->setValue(3);
    m_tolerance->setKeyboardTracking(false);
    m_tolerance->setToolTip(tr("Average difference between the values, compared to the range of the map"));
    m_mode = new QComboBox();
    m_mode->addItem(tr("Change by the same amount"), true);
    m_mode->addItem(tr("Set to the same values"), false);
    auto *row = new QHBoxLayout();
    row->addWidget(new QLabel(tr("May differ by:")));
    row->addWidget(m_tolerance);
    row->addSpacing(16);
    row->addWidget(new QLabel(tr("Edited cells:")));
    row->addWidget(m_mode);
    row->addStretch(1);
    root->addLayout(row);

    m_table = new QTableWidget(0, 5);
    m_table->setHorizontalHeaderLabels({tr("Map"), tr("Address"), tr("Difference"), tr("Cells to change"), tr("Note")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setMinimumSectionSize(90);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    root->addWidget(m_table, 1);
    m_summary = new QLabel();
    m_summary->setWordWrap(true);
    root->addWidget(m_summary);
    m_add = new QCheckBox(tr("Add the ticked places that are not in the map list yet"));
    m_add->setChecked(true);
    root->addWidget(m_add);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_apply = buttons->addButton(tr("Apply"), QDialogButtonBox::AcceptRole);
    m_apply->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    connect(m_tolerance, &QDoubleSpinBox::valueChanged, this, &TwinMapsDlg::search);
    connect(m_mode, &QComboBox::currentIndexChanged, this, &TwinMapsDlg::refresh);
    connect(m_add, &QCheckBox::toggled, this, &TwinMapsDlg::refresh);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (item->column() == 0) refresh();
    });
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int r, int) {
        emit goToRequested(m_twins[r].map.address);
    });
    search();
}

bool TwinMapsDlg::ticked(int row) const { return m_table->item(row, 0)->checkState() == Qt::Checked; }

void TwinMapsDlg::search()
{
    m_twins = twins::find(m_original, m_current, m_reference, m_maps, m_order, m_tolerance->value() / 100);
    const QSignalBlocker quiet(m_table);
    m_table->setRowCount(int(m_twins.size()));
    for (int r = 0; r < m_twins.size(); ++r) {
        const twins::Twin &t = m_twins[r];
        QStringList note;
        if (!t.sameAxes) note << tr("other axis values");
        if (t.edited) note << tr("already edited");
        if (t.plain) note << tr("too few values to be sure");
        const QString columns[] = {
            t.known ? t.map.name : tr("(not in the map list)"),
            QStringLiteral("0x%1").arg(t.map.address, 6, 16, QLatin1Char('0')),
            t.difference == 0 ? tr("identical") : QStringLiteral("%1 %").arg(t.difference * 100, 0, 'f', 2),
            QString(), note.join(QStringLiteral(", "))};
        for (int c = 0; c < 5; ++c) m_table->setItem(r, c, new QTableWidgetItem(columns[c]));
        m_table->item(r, 0)->setFlags(m_table->item(r, 0)->flags() | Qt::ItemIsUserCheckable);
        // Only what is certain is ticked in advance.
        m_table->item(r, 0)->setCheckState(t.difference == 0 && t.sameAxes && !t.edited && !t.plain ? Qt::Checked : Qt::Unchecked);
    }
    refresh();
}

void TwinMapsDlg::refresh()
{
    const QSignalBlocker quiet(m_table);
    const bool asDifference = m_mode->currentData().toBool();
    m_transfers.clear();
    int cells = 0, clamped = 0, chosen = 0;
    for (int r = 0; r < m_twins.size(); ++r) {
        m_transfers << twins::transfer(m_original, m_current, m_reference, m_twins[r].map, m_order, asDifference);
        m_table->item(r, 3)->setText(QString::number(m_transfers[r].changed));
        if (!ticked(r)) continue;
        ++chosen;
        cells += m_transfers[r].changed;
        clamped += m_transfers[r].clamped;
    }
    const int start = int(m_reference.cellDataStart()), length = m_reference.cellDataLength();
    QStringList text;
    if (m_twins.isEmpty()) text << tr("No copy of this map was found.");
    else if (m_original.mid(start, length) == m_current.mid(start, length))
        text << tr("%1 has not been edited yet, so there is nothing to carry over.").arg(m_reference.name);
    else text << tr("%1 cells in %2 copies will change.").arg(cells).arg(chosen);
    if (clamped) text << tr("%1 cells hit the limit of the data type.").arg(clamped);
    m_summary->setText(text.join(QLatin1Char(' ')));
    m_apply->setEnabled(cells || !newMaps().isEmpty());
}

mapgrid::Patches TwinMapsDlg::patches() const
{
    mapgrid::Patches all;
    for (int r = 0; r < m_twins.size(); ++r)
        if (ticked(r)) all += m_transfers[r].patches;
    return all;
}

QVector<MapInfo> TwinMapsDlg::newMaps() const
{
    QVector<MapInfo> added;
    if (!m_add->isChecked()) return added;
    QSet<QString> names;
    for (const MapInfo &m : m_maps) names.insert(m.name);
    for (int r = 0; r < m_twins.size(); ++r) {
        if (!ticked(r) || m_twins[r].known) continue;
        MapInfo m = m_twins[r].map;
        int n = 2;
        do m.name = QStringLiteral("%1 (%2)").arg(m_reference.name).arg(n++); while (names.contains(m.name));
        names.insert(m.name);
        m.id.clear();
        added << m;
    }
    return added;
}
