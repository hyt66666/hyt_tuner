/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "AxisEditDlg.h"
#include "edit/CellColorDelegate.h"
#include "uiwidgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>
#include <limits>

namespace {
QString number(double v) { return QString::number(v, 'g', 8); }
QString cellText(const MapInfo &m, double v)
{
    if (!std::isfinite(v)) return QStringLiteral("—");
    return m.hasScaling ? m.scaling.formatValue(v) : number(v);
}
QString axisTitle(const QString &letter, const AxisInfo &a)
{
    QString s = letter;
    if (!a.inputName.isEmpty() && a.inputName != QLatin1String("NO_INPUT_QUANTITY"))
        s += QStringLiteral(" — ") + a.inputName;
    if (a.hasScaling && !a.scaling.unit.isEmpty()) s += QStringLiteral(" [%1]").arg(a.scaling.unit);
    return s;
}
} // namespace

AxisEditDlg::AxisEditDlg(const QByteArray &rom, ByteOrder bo, const QVector<MapInfo> &projectMaps,
                         const MapInfo &map, QWidget *parent)
    : QDialog(parent), m_rom(rom), m_bo(bo), m_projectMaps(projectMaps), m_map(map)
{
    setWindowTitle(tr("Edit axis — %1").arg(map.name));
    resize(900, 540);
    auto *root = new QVBoxLayout(this);

    auto *top = new QHBoxLayout();
    top->addWidget(new QLabel(tr("Axis:")));
    m_axis = new QComboBox();
    m_axis->addItem(axisTitle(QStringLiteral("X"), map.xAxis), int(AxisEdit::Which::X));
    if (mapgrid::rows(map) > 1)
        m_axis->addItem(axisTitle(QStringLiteral("Y"), map.yAxis), int(AxisEdit::Which::Y));
    top->addWidget(m_axis, 1);
    m_even = new QPushButton(tr("Even spacing"));
    m_even->setToolTip(tr("Spread the points evenly between the first and the last one"));
    m_reset = new QPushButton(tr("Reset"));
    top->addWidget(m_even);
    top->addWidget(m_reset);
    root->addLayout(top);

    auto *middle = new QHBoxLayout();
    m_points = new QTableWidget(0, 2);
    m_points->setObjectName(QStringLiteral("axisPoints"));
    m_points->setHorizontalHeaderLabels({tr("Current"), tr("New")});
    m_points->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_points->setFixedWidth(260);
    middle->addWidget(m_points);
    auto *right = new QVBoxLayout();
    right->addWidget(new QLabel(tr("Map after the change (changed cells are highlighted)")));
    m_preview = new QTableWidget();
    m_preview->setItemDelegate(new CellColorDelegate(m_preview));
    m_preview->setEditTriggers(QAbstractItemView::NoEditTriggers);
    right->addWidget(m_preview, 1);
    middle->addLayout(right, 1);
    root->addLayout(middle, 1);

    m_keepShape = new QCheckBox(tr("Recalculate the cells so the curve keeps its shape"));
    m_keepShape->setChecked(true);
    root->addWidget(m_keepShape);
    m_shared = new QLabel();
    m_shared->setWordWrap(true);
    root->addWidget(m_shared);
    m_status = new QLabel();
    m_status->setWordWrap(true);
    root->addWidget(m_status);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_apply = buttons->addButton(tr("Apply"), QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    connect(m_axis, &QComboBox::currentIndexChanged, this, [this] { loadAxis(); });
    connect(m_keepShape, &QCheckBox::toggled, this, [this] { refresh(); });
    connect(m_points, &QTableWidget::itemChanged, this, [this] { if (!m_loading) refresh(); });
    connect(m_reset, &QPushButton::clicked, this, [this] { setNewValues(m_old); });
    connect(m_even, &QPushButton::clicked, this, [this] {
        const int n = m_points->rowCount();
        if (n < 3) return;
        const double a = m_points->item(0, 1)->text().toDouble();
        const double b = m_points->item(n - 1, 1)->text().toDouble();
        QVector<double> v(n);
        for (int i = 0; i < n; ++i) v[i] = a + (b - a) * i / (n - 1);
        setNewValues(v);
    });

    // Start on the first axis that can really be edited.
    if (!AxisEdit::blocker(rom, map, AxisEdit::Which::X, bo).isEmpty() && m_axis->count() > 1
        && AxisEdit::blocker(rom, map, AxisEdit::Which::Y, bo).isEmpty())
        m_axis->setCurrentIndex(1);
    else
        loadAxis();
}

AxisEdit::Which AxisEditDlg::which() const { return AxisEdit::Which(m_axis->currentData().toInt()); }

void AxisEditDlg::setNewValues(const QVector<double> &values)
{
    m_loading = true;
    for (int i = 0; i < values.size() && i < m_points->rowCount(); ++i)
        m_points->item(i, 1)->setText(number(values[i]));
    m_loading = false;
    refresh();
}

void AxisEditDlg::loadAxis()
{
    const bool isX = which() == AxisEdit::Which::X;
    const int n = isX ? mapgrid::columns(m_map) : mapgrid::rows(m_map);
    const QString blocked = AxisEdit::blocker(m_rom, m_map, which(), m_bo);
    m_old = mapgrid::axisValues(m_rom, isX ? m_map.xAxis : m_map.yAxis, n, m_bo);

    m_loading = true;
    m_points->setRowCount(int(m_old.size()));
    for (int i = 0; i < m_old.size(); ++i) {
        auto *cur = new QTableWidgetItem(number(m_old[i]));
        cur->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_points->setItem(i, 0, cur);
        m_points->setItem(i, 1, new QTableWidgetItem(number(m_old[i])));
    }
    m_loading = false;
    for (QWidget *w : {static_cast<QWidget *>(m_even), static_cast<QWidget *>(m_reset),
                       static_cast<QWidget *>(m_points), static_cast<QWidget *>(m_keepShape)})
        w->setEnabled(blocked.isEmpty());
    refresh();
}

void AxisEditDlg::refresh()
{
    QVector<double> values;
    QString problem;
    for (int i = 0; i < m_points->rowCount(); ++i) {
        const QString text = m_points->item(i, 1)->text().trimmed();
        // A value the user left alone keeps full precision, not the shown text.
        bool ok = true;
        const double v = text == number(m_old[i]) ? m_old[i] : text.toDouble(&ok);
        if (!ok && problem.isEmpty())
            problem = tr("Breakpoint %1 is not a number").arg(i + 1);
        values << v;
    }
    const QString blocked = AxisEdit::blocker(m_rom, m_map, which(), m_bo);
    m_result = {};
    if (!blocked.isEmpty()) problem = blocked;
    if (problem.isEmpty()) {
        m_result = AxisEdit::compute(m_rom, m_projectMaps, m_map, which(), m_bo,
                                     values, m_keepShape->isChecked());
        problem = m_result.problem;
    }

    // ── Preview grid ─────────────────────────────────────────────────────
    const mapgrid::Grid now = mapgrid::load(m_rom, m_map, m_bo);
    const mapgrid::Grid &shown = m_result.after.isValid() ? m_result.after : now;
    m_preview->setRowCount(shown.rows);
    m_preview->setColumnCount(shown.cols);
    auto labels = [&](AxisEdit::Which w, const AxisInfo &a, int n) {
        const QVector<double> v = w == which() && !m_result.axis.isEmpty()
            ? m_result.axis : mapgrid::axisValues(m_rom, a, n, m_bo);
        QStringList out;
        for (int i = 0; i < n; ++i)
            out << (i < v.size() ? (a.hasScaling ? a.scaling.formatValue(v[i]) : number(v[i]))
                                 : QString::number(i + 1));
        return out;
    };
    m_preview->setHorizontalHeaderLabels(labels(AxisEdit::Which::X, m_map.xAxis, shown.cols));
    m_preview->setVerticalHeaderLabels(labels(AxisEdit::Which::Y, m_map.yAxis, shown.rows));
    for (int r = 0; r < shown.rows; ++r)
        for (int c = 0; c < shown.cols; ++c) {
            auto *item = new QTableWidgetItem(cellText(m_map, shown.at(r, c)));
            item->setTextAlignment(Qt::AlignCenter);
            if (shown.at(r, c) != now.at(r, c)) {
                item->setBackground(Theme::fill(0.10));
                item->setToolTip(tr("Before: %1").arg(cellText(m_map, now.at(r, c))));
            }
            m_preview->setItem(r, c, item);
        }
    m_preview->horizontalHeader()->setMinimumSectionSize(72);     // header text is styled wider than measured
    m_preview->resizeColumnsToContents();

    // ── Text ─────────────────────────────────────────────────────────────
    QString shared;
    if (!m_result.maps.isEmpty()) {
        const QString names = m_result.maps.mid(0, 6).join(QStringLiteral(", "))
            + (m_result.maps.size() > 6 ? QStringLiteral(" …") : QString());
        shared = m_keepShape->isChecked()
            ? tr("%1 other maps use this axis and are recalculated too: %2")
                  .arg(m_result.maps.size()).arg(names)
            : tr("Careful: %1 other maps use this axis and will shift: %2")
                  .arg(m_result.maps.size()).arg(names);
        if (!m_result.notConverted.isEmpty())
            shared += QLatin1Char('\n') + tr("Could not be recalculated and will shift: %1")
                                              .arg(m_result.notConverted.join(QStringLiteral(", ")));
    }
    m_shared->setText(shared);
    m_shared->setVisible(!shared.isEmpty());
    m_shared->setStyleSheet(Theme::css(QStringLiteral("color:%1;").arg(QLatin1String(Theme::warning))));

    QString status = problem;
    if (problem.isEmpty()) {
        status = m_result.patches.isEmpty()
            ? tr("Type new breakpoints in the right column.")
            : tr("%1 breakpoints and %2 cells will change. Between the points the curve can "
                 "differ slightly from the original.")
                  .arg(m_result.patches.size() - m_result.cellsChanged).arg(m_result.cellsChanged);
        if (m_result.cellsClamped)
            status += QLatin1Char(' ')
                + tr("%1 cells hit the limit of the data type").arg(m_result.cellsClamped);
    }
    m_status->setText(status);
    m_status->setStyleSheet(Theme::css(problem.isEmpty() ? QString()
        : QStringLiteral("color:%1;").arg(QLatin1String(Theme::danger))));
    m_apply->setEnabled(problem.isEmpty() && !m_result.patches.isEmpty());
}
