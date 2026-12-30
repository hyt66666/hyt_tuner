/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ChangeTransferDlg.h"
#include "edit/CellColorDelegate.h"
#include "project.h"
#include "romparser.h"
#include "uiwidgets.h"

#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>

namespace {
enum Column { ColMap, ColFrom, ColTo, ColMatch, ColCells, ColNote, ColCount };
constexpr int kNoTarget = -1, kFileTarget = -2, kBrowse = -3;
QString hex(uint32_t a) { return QStringLiteral("0x%1").arg(a, 6, 16, QLatin1Char('0')); }
} // namespace

ChangeTransferDlg::ChangeTransferDlg(const Project *source, const QVector<Project *> &targets,
                                     QWidget *parent)
    : QDialog(parent), m_targets(targets)
{
    m_source = {source->originalData, source->currentData, source->maps, source->byteOrder};
    setWindowTitle(tr("Transfer changes from %1").arg(source->displayName()));
    resize(1040, 660);
    auto *root = new QVBoxLayout(this);

    auto *top = new QHBoxLayout();
    top->addWidget(new QLabel(tr("Transfer to:")));
    m_targetBox = new QComboBox();
    m_targetBox->addItem(tr("Choose the target…"), kNoTarget);
    for (int i = 0; i < targets.size(); ++i) m_targetBox->addItem(targets[i]->fullTitle(), i);
    m_targetBox->addItem(tr("Open a ROM file…"), kBrowse);
    top->addWidget(m_targetBox, 1);
    top->addSpacing(12);
    top->addWidget(new QLabel(tr("Values:")));
    m_mode = new QComboBox();
    m_mode->addItem(tr("Same final values"), int(ChangeTransfer::Mode::Absolute));
    m_mode->addItem(tr("Same change in percent"), int(ChangeTransfer::Mode::Percent));
    m_mode->addItem(tr("Same difference"), int(ChangeTransfer::Mode::Difference));
    m_mode->setToolTip(tr("Percent and difference start from the factory values of the target"));
    top->addWidget(m_mode);
    root->addLayout(top);

    auto *split = new QSplitter(Qt::Vertical);
    m_table = new QTableWidget(0, ColCount);
    m_table->setHorizontalHeaderLabels({tr("Map"), tr("From"), tr("To"), tr("Match"),
                                        tr("Cells"), tr("Note")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setMinimumSectionSize(84);     // header text is styled wider than measured
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(ColNote, QHeaderView::Stretch);
    split->addWidget(m_table);

    auto *lower = new QWidget();
    auto *lowerLay = new QVBoxLayout(lower);
    lowerLay->setContentsMargins(0, 4, 0, 0);
    m_caption = new QLabel();
    lowerLay->addWidget(m_caption);
    m_preview = new QTableWidget();
    m_preview->setItemDelegate(new CellColorDelegate(m_preview));
    m_preview->setEditTriggers(QAbstractItemView::NoEditTriggers);
    lowerLay->addWidget(m_preview, 1);
    split->addWidget(lower);
    split->setSizes({360, 240});
    root->addWidget(split, 1);

    m_summary = new QLabel();
    m_summary->setWordWrap(true);
    root->addWidget(m_summary);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_apply = buttons->addButton(tr("Transfer"), QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    connect(m_targetBox, &QComboBox::activated, this, [this] {
        const int id = m_targetBox->currentData().toInt();
        if (id == kBrowse) { openFile(); return; }
        if (id >= 0) {
            const Project *p = m_targets[id];
            const bool hasStock = p->originalData.size() == p->currentData.size();
            m_target = {hasStock ? p->originalData : p->currentData, p->currentData,
                        p->maps, p->byteOrder};
        }
        locate();
    });
    connect(m_mode, &QComboBox::currentIndexChanged, this, [this] { fill(); });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] { updatePreview(); });
    connect(m_table, &QTableWidget::itemChanged, this, [this] { if (!m_filling) updateSummary(); });
    updateSummary();
}

Project *ChangeTransferDlg::targetProject() const
{
    const int id = m_targetBox->currentData().toInt();
    return id >= 0 ? m_targets[id] : nullptr;
}

void ChangeTransferDlg::openFile()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Open a ROM file"), {},
        tr("ROM files (*.bin *.rom *.ori *.hex *.s19 *.srec);;All files (*)"));
    ParsedROM rom;
    if (!path.isEmpty()) {
        rom = parseROMFile(path);
        if (!rom.ok || rom.data.isEmpty())
            QMessageBox::warning(this, windowTitle(),
                                 tr("Could not open %1").arg(path) + QLatin1Char('\n') + rom.error);
    }
    if (rom.data.isEmpty()) {
        m_targetBox->setCurrentIndex(0);
        locate();
        return;
    }
    const int old = m_targetBox->findData(kFileTarget);
    if (old >= 0) m_targetBox->removeItem(old);
    m_file = path;
    m_targetBox->insertItem(m_targetBox->count() - 1,
                            tr("File: %1").arg(QFileInfo(path).fileName()), kFileTarget);
    m_targetBox->setCurrentIndex(m_targetBox->findData(kFileTarget));
    m_target = {rom.data, rom.data, {}, m_source.byteOrder};
    locate();
}

void ChangeTransferDlg::locate()
{
    m_items.clear();
    if (m_targetBox->currentData().toInt() != kNoTarget) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        m_items = ChangeTransfer::locate(m_source, m_target);
        QApplication::restoreOverrideCursor();
    }
    fill();
}

void ChangeTransferDlg::fill()
{
    m_filling = true;
    const int selected = m_table->currentRow();
    m_table->setRowCount(int(m_items.size()));
    for (int i = 0; i < m_items.size(); ++i) {
        ChangeTransfer::Item &it = m_items[i];
        ChangeTransfer::fill(it, m_source, m_target,
                             ChangeTransfer::Mode(m_mode->currentData().toInt()));
        const bool usable = it.problem.isEmpty() && it.changed > 0;
        const QString note = it.problem.isEmpty() ? it.notes().join(QStringLiteral("; ")) : it.problem;
        const QString text[ColCount] = {
            it.source.name, hex(it.source.address), it.located ? hex(it.target.address) : QString(),
            it.located ? QStringLiteral("%1 %").arg(it.score) : QStringLiteral("—"),
            QString::number(it.changed), note};
        for (int c = 0; c < ColCount; ++c) {
            auto *item = new QTableWidgetItem(text[c]);
            item->setToolTip(text[c]);
            if (c == ColMap) {
                item->setFlags(usable ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable
                                      : Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                item->setCheckState(usable && it.recommended ? Qt::Checked : Qt::Unchecked);
            }
            if (c == ColMatch)
                item->setForeground(Theme::color(QColor(QLatin1String(
                    it.score >= ChangeTransfer::kSafeScore ? Theme::success
                    : it.score >= 50 ? Theme::warning : Theme::danger))));
            m_table->setItem(i, c, item);
        }
    }
    m_filling = false;
    if (!m_items.isEmpty()) m_table->selectRow(qBound(0, selected, int(m_items.size()) - 1));
    updatePreview();
    updateSummary();
}

void ChangeTransferDlg::updatePreview()
{
    const int row = m_table->currentRow();
    const bool ok = row >= 0 && row < m_items.size() && m_items[row].after.isValid();
    m_caption->setVisible(ok);
    if (!ok) {
        m_preview->setRowCount(0);
        m_preview->setColumnCount(0);
        return;
    }
    const ChangeTransfer::Item &it = m_items[row];
    m_caption->setText(tr("%1 in the target after the transfer (changed cells are highlighted)")
                           .arg(it.source.name));
    m_preview->setRowCount(it.after.rows);
    m_preview->setColumnCount(it.after.cols);
    auto labels = [&](const AxisInfo &a, int n) {
        const auto v = mapgrid::axisValues(m_target.current, a, n, m_target.byteOrder);
        QStringList out;
        for (int i = 0; i < n; ++i)
            out << (i < v.size() ? (a.hasScaling ? a.scaling.formatValue(v[i])
                                                 : QString::number(v[i], 'g', 8))
                                 : QString::number(i + 1));
        return out;
    };
    m_preview->setHorizontalHeaderLabels(labels(it.target.xAxis, it.after.cols));
    m_preview->setVerticalHeaderLabels(labels(it.target.yAxis, it.after.rows));
    auto fmt = [&](double v) {
        if (!std::isfinite(v)) return QStringLiteral("—");
        return it.target.hasScaling ? it.target.scaling.formatValue(v) : QString::number(v, 'g', 8);
    };
    for (int r = 0; r < it.after.rows; ++r)
        for (int c = 0; c < it.after.cols; ++c) {
            auto *item = new QTableWidgetItem(fmt(it.after.at(r, c)));
            item->setTextAlignment(Qt::AlignCenter);
            if (it.after.at(r, c) != it.before.at(r, c)) {
                item->setBackground(Theme::fill(0.10));
                item->setToolTip(tr("Before: %1").arg(fmt(it.before.at(r, c))));
            }
            m_preview->setItem(r, c, item);
        }
    m_preview->horizontalHeader()->setMinimumSectionSize(72);     // header text is styled wider than measured
    m_preview->resizeColumnsToContents();
}

int ChangeTransferDlg::selectedCount() const
{
    int n = 0;
    for (int i = 0; i < m_items.size(); ++i)
        if (m_table->item(i, ColMap)->checkState() == Qt::Checked) ++n;
    return n;
}

void ChangeTransferDlg::updateSummary()
{
    const int selected = selectedCount();
    int unsafe = 0;
    for (int i = 0; i < m_items.size(); ++i)
        if (!m_items[i].recommended && m_table->item(i, ColMap)->checkState() == Qt::Checked) ++unsafe;

    QString text;
    if (m_targetBox->currentData().toInt() == kNoTarget)
        text = tr("%1 maps were changed in this project.")
                   .arg(ChangeTransfer::editedMaps(m_source).size());
    else {
        text = tr("%1 of %2 changed maps are selected. Maps that are not certain are left "
                  "unticked — check their values below before you tick them.")
                   .arg(selected).arg(m_items.size());
        if (m_source.stock.size() != m_target.stock.size())
            text += QLatin1Char(' ') + tr("Careful: the two ROMs have different sizes.");
    }
    if (unsafe) text += QLatin1Char(' ') + tr("%1 selected maps are not confirmed.").arg(unsafe);
    m_summary->setText(text);
    m_summary->setStyleSheet(Theme::css(unsafe ? QStringLiteral("color:%1;").arg(QLatin1String(Theme::warning))
                                    : QString()));
    m_apply->setEnabled(selected > 0);
}

mapgrid::Patches ChangeTransferDlg::patches() const
{
    mapgrid::Patches all;
    for (int i = 0; i < m_items.size(); ++i)
        if (m_table->item(i, ColMap)->checkState() == Qt::Checked) all += m_items[i].patches;
    return all;
}

QVector<MapInfo> ChangeTransferDlg::targetMaps() const
{
    QVector<MapInfo> maps;
    for (const auto &it : m_items)
        if (it.located && it.problem.isEmpty()) maps.append(it.target);
    return maps;
}
