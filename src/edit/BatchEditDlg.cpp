/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "BatchEditDlg.h"
#include "uiwidgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {
QDoubleSpinBox *numberBox()
{
    auto *box = new QDoubleSpinBox();
    box->setRange(-1e9, 1e9);
    box->setDecimals(4);
    box->setMinimumWidth(120);
    return box;
}
QString unitOf(const MapInfo &m) { return m.hasScaling ? m.scaling.unit : QString(); }
QString range(const MapInfo &m, double lo, double hi)
{
    auto fmt = [&](double v) {
        return m.hasScaling ? m.scaling.formatValue(v) : QString::number(v, 'g', 8);
    };
    return lo == hi ? fmt(lo) : fmt(lo) + QStringLiteral(" … ") + fmt(hi);
}
} // namespace

BatchEditDlg::BatchEditDlg(const QByteArray &rom, const QByteArray &original, ByteOrder bo,
                           const QVector<MapInfo> &maps, const QVector<QPoint> &cells,
                           QWidget *parent)
    : QDialog(parent), m_rom(rom), m_original(original), m_bo(bo), m_maps(maps)
{
    if (maps.size() == 1) m_cells = cells;
    setWindowTitle(maps.size() == 1 ? tr("Edit values — %1").arg(maps.first().name)
                                    : tr("Edit %1 maps").arg(maps.size()));
    resize(780, 480);

    auto *root = new QVBoxLayout(this);

    using Op = BatchEdit::Op;
    m_op = new QComboBox();
    m_op->addItem(tr("Change by percent"),    int(Op::Percent));
    m_op->addItem(tr("Add value"),            int(Op::Add));
    m_op->addItem(tr("Set to value"),         int(Op::Set));
    m_op->addItem(tr("Formula"),              int(Op::Formula));
    m_op->addItem(tr("Add raw steps"),        int(Op::RawAdd));
    m_op->addItem(tr("Restore original"),     int(Op::Restore));
    m_value = numberBox();
    m_formula = new QLineEdit(QStringLiteral("x * 1.05"));
    m_formula->setObjectName(QStringLiteral("formulaEdit"));
    m_formula->setClearButtonEnabled(true);

    auto *opRow = new QHBoxLayout();
    opRow->addWidget(m_op);
    opRow->addWidget(m_value);
    opRow->addWidget(m_formula, 1);
    opRow->addStretch(0);
    root->addLayout(opRow);

    m_help = new QLabel(
        tr("x = current value, ori = original value, xaxis / yaxis = breakpoints, "
           "col / row = cell number.\n"
           "Functions: min, max, clamp, round, floor, ceil, abs, sqrt, if.   "
           "Example: if(xaxis > 3000, x * 1.05, x)"));
    m_help->setWordWrap(true);
    m_help->setStyleSheet(Theme::css(QStringLiteral("color:%1;").arg(Theme::textMuted())));
    root->addWidget(m_help);

    m_useMin = new QCheckBox(tr("Not below"));
    m_useMax = new QCheckBox(tr("Not above"));
    m_min = numberBox();
    m_max = numberBox();
    auto *limitRow = new QHBoxLayout();
    limitRow->addWidget(m_useMin);
    limitRow->addWidget(m_min);
    limitRow->addSpacing(12);
    limitRow->addWidget(m_useMax);
    limitRow->addWidget(m_max);
    limitRow->addStretch(1);
    root->addLayout(limitRow);

    m_table = new QTableWidget(int(m_maps.size()), 6);
    m_table->setHorizontalHeaderLabels({tr("Map"), tr("Changed cells"), tr("Before"),
                                        tr("After"), tr("Unit"), tr("Note")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setMinimumSectionSize(84);     // header text is styled wider than measured
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    root->addWidget(m_table, 1);

    m_summary = new QLabel();
    m_summary->setWordWrap(true);
    root->addWidget(m_summary);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_apply = buttons->addButton(tr("Apply"), QDialogButtonBox::AcceptRole);
    m_apply->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &BatchEditDlg::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    // Recalculate shortly after typing stops, so hundreds of maps stay fluid.
    auto *timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(150);
    connect(timer, &QTimer::timeout, this, &BatchEditDlg::refresh);
    auto later = [this, timer] { m_apply->setEnabled(false); timer->start(); };
    connect(m_op, &QComboBox::currentIndexChanged, this, [this, later] {
        const auto op = Op(m_op->currentData().toInt());
        m_value->setVisible(op != Op::Formula && op != Op::Restore);
        m_value->setSuffix(op == Op::Percent ? QStringLiteral(" %") : QString());
        m_formula->setVisible(op == Op::Formula);
        m_help->setVisible(op == Op::Formula);
        for (QWidget *w : {static_cast<QWidget *>(m_useMin), static_cast<QWidget *>(m_useMax),
                           static_cast<QWidget *>(m_min), static_cast<QWidget *>(m_max)})
            w->setVisible(op != Op::Restore);
        later();
    });
    for (auto *box : {m_value, m_min, m_max})
        connect(box, &QDoubleSpinBox::valueChanged, this, later);
    connect(m_formula, &QLineEdit::textChanged, this, later);
    for (auto *check : {m_useMin, m_useMax})
        connect(check, &QCheckBox::toggled, this, [this, later] {
            m_min->setEnabled(m_useMin->isChecked());
            m_max->setEnabled(m_useMax->isChecked());
            later();
        });
    m_min->setEnabled(false);
    m_max->setEnabled(false);
    emit m_op->currentIndexChanged(0);
    refresh();
}

void BatchEditDlg::setOperation(BatchEdit::Op op)
{
    m_op->setCurrentIndex(m_op->findData(int(op)));
    if (op == BatchEdit::Op::Formula) {
        m_formula->setFocus();
        m_formula->selectAll();
    }
    refresh();
}

BatchEdit::Request BatchEditDlg::request() const
{
    BatchEdit::Request rq;
    rq.op = BatchEdit::Op(m_op->currentData().toInt());
    rq.value = m_value->value();
    if (rq.op == BatchEdit::Op::Formula) rq.formula.parse(m_formula->text());
    if (rq.op != BatchEdit::Op::Restore) {
        rq.hasMin = m_useMin->isChecked();
        rq.hasMax = m_useMax->isChecked();
        rq.min = m_min->value();
        rq.max = m_max->value();
    }
    return rq;
}

void BatchEditDlg::refresh()
{
    const BatchEdit::Request rq = request();
    QString blocked;
    if (rq.op == BatchEdit::Op::Formula && !rq.formula.isValid())
        blocked = rq.formula.errorString();
    else if (rq.hasMin && rq.hasMax && rq.min > rq.max)
        blocked = tr("The lower limit is above the upper limit");

    m_results.clear();
    int changedMaps = 0, changedCells = 0, clamped = 0, problems = 0;
    QSet<QString> units;
    m_table->setUpdatesEnabled(false);
    for (int i = 0; i < m_maps.size(); ++i) {
        const MapInfo &m = m_maps[i];
        const BatchEdit::Result r = blocked.isEmpty()
            ? BatchEdit::compute(m_rom, m_original, m, m_bo, rq, m_cells) : BatchEdit::Result();
        QStringList note;
        if (!r.problem.isEmpty()) { note << r.problem; ++problems; }
        if (r.clamped) note << tr("%1 cells hit the limit of the data type").arg(r.clamped);
        if (r.skipped) note << tr("%1 cells have no result and stay unchanged").arg(r.skipped);
        const bool shown = !r.cells.isEmpty();
        const QString columns[] = {
            m.name,
            shown ? QStringLiteral("%1 / %2").arg(r.changed).arg(r.cells.size() + r.skipped) : QString(),
            shown ? range(m, r.oldMin, r.oldMax) : QString(),
            shown ? range(m, r.newMin, r.newMax) : QString(),
            unitOf(m), note.join(QStringLiteral("; "))};
        for (int c = 0; c < 6; ++c) {
            auto *item = new QTableWidgetItem(columns[c]);
            if (c == 5) {
                item->setForeground(Theme::color(QColor(QLatin1String(Theme::warning))));
                item->setToolTip(columns[c]);
            }
            m_table->setItem(i, c, item);
        }
        if (r.changed) { ++changedMaps; units.insert(unitOf(m)); }
        changedCells += r.changed;
        clamped += r.clamped;
        m_results.append(r);
    }
    m_table->setUpdatesEnabled(true);

    QString text = blocked;
    if (blocked.isEmpty()) {
        text = tr("%1 cells in %2 maps will change.").arg(changedCells).arg(changedMaps);
        if (problems) text += QLatin1Char(' ') + tr("%1 maps cannot be edited and are left out.").arg(problems);
        const bool absolute = rq.op == BatchEdit::Op::Add || rq.op == BatchEdit::Op::Set
                              || rq.hasMin || rq.hasMax;
        if (absolute && units.size() > 1)
            text += QLatin1Char(' ') + tr("Careful: these maps use different units.");
    }
    m_summary->setText(text);
    m_summary->setStyleSheet(Theme::css(blocked.isEmpty() ? QString()
        : QStringLiteral("color:%1;").arg(QLatin1String(Theme::danger))));
    m_apply->setEnabled(blocked.isEmpty() && changedCells > 0);
}

mapgrid::Patches BatchEditDlg::patches() const
{
    mapgrid::Patches all;
    for (const auto &r : m_results) all += r.patches();
    return all;
}

void BatchEditDlg::accept()
{
    refresh();                       // Enter may arrive before the preview timer
    if (!m_apply->isEnabled()) return;
    int clamped = 0;
    for (const auto &r : m_results) clamped += r.clamped;
    if (clamped && QMessageBox::question(this, windowTitle(),
            tr("%1 cells do not fit their data type and will be written as the nearest "
               "possible value. Continue?").arg(clamped),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    QDialog::accept();
}
