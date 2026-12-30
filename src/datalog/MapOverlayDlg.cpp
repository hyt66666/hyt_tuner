/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "MapOverlayDlg.h"
#include "edit/CellColorDelegate.h"
#include "LogReader.h"
#include "UnitNormalizer.h"
#include "uiwidgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMap>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>

namespace datalog {

namespace {
QString unitOf(const AxisInfo &a) { return a.hasScaling ? a.scaling.unit : QString(); }
QString unitOf(const MapInfo &m)  { return m.hasScaling ? m.scaling.unit : QString(); }
QString axisText(const AxisInfo &a, double v)
{
    return a.hasScaling ? a.scaling.formatValue(v) : QString::number(v, 'g', 8);
}
} // namespace

QVector<MapInfo> MapOverlayDlg::usableMaps(const QByteArray &rom, ByteOrder bo,
                                           const QVector<MapInfo> &maps)
{
    QVector<MapInfo> out;
    for (const MapInfo &m : maps) {
        const int c = mapgrid::columns(m), r = mapgrid::rows(m);
        if (c * r < 2 || !mapgrid::fits(rom, m)) continue;
        if (mapgrid::direction(mapgrid::axisValues(rom, m.xAxis, c, bo)) == 0) continue;
        if (r > 1 && mapgrid::direction(mapgrid::axisValues(rom, m.yAxis, r, bo)) == 0) continue;
        out.append(m);
    }
    return out;
}

MapOverlayDlg::MapOverlayDlg(const QByteArray &rom, ByteOrder bo, const QVector<MapInfo> &maps,
                             const MapInfo *initial, QWidget *parent)
    : QDialog(parent), m_rom(rom), m_bo(bo), m_maps(maps)
{
    setWindowTitle(tr("Log on map"));
    resize(980, 640);
    auto *root = new QVBoxLayout(this);

    auto *fileRow = new QHBoxLayout();
    m_file = new QLabel();
    auto *browse = new QPushButton(tr("Open another log…"));
    connect(browse, &QPushButton::clicked, this, &MapOverlayDlg::browseRequested);
    fileRow->addWidget(m_file, 1);
    fileRow->addWidget(browse);
    root->addLayout(fileRow);

    auto *grid = new QGridLayout();
    grid->setColumnStretch(1, 1);
    m_map = new QComboBox();
    m_map->setEditable(true);                       // type to search
    m_map->setInsertPolicy(QComboBox::NoInsert);
    int current = 0;
    for (int i = 0; i < m_maps.size(); ++i) {
        m_map->addItem(m_maps[i].name);
        if (initial && m_maps[i] == *initial) current = i;
    }
    m_map->completer()->setFilterMode(Qt::MatchContains);
    m_map->completer()->setCompletionMode(QCompleter::PopupCompletion);
    m_map->setCurrentIndex(current);
    grid->addWidget(new QLabel(tr("Map:")), 0, 0);
    grid->addWidget(m_map, 0, 1);
    m_x = addRow(grid, 1, tr("X axis:"));
    m_y = addRow(grid, 2, tr("Y axis:"));
    m_z = addRow(grid, 3, tr("Value:"));
    root->addLayout(grid);

    auto *showRow = new QHBoxLayout();
    showRow->addWidget(new QLabel(tr("Show:")));
    m_show = new QComboBox();
    m_show->addItem(tr("Number of samples"),    int(Show::Hits));
    m_show->addItem(tr("Average"),              int(Show::Mean));
    m_show->addItem(tr("Minimum"),              int(Show::Min));
    m_show->addItem(tr("Maximum"),              int(Show::Max));
    m_show->addItem(tr("Average minus map value"), int(Show::MinusMap));
    m_show->addItem(tr("Average in % of the map value"), int(Show::PercentOfMap));
    showRow->addWidget(m_show);
    m_wot = new QCheckBox(tr("Full-throttle pulls only"));
    showRow->addSpacing(12);
    showRow->addWidget(m_wot);
    showRow->addStretch(1);
    root->addLayout(showRow);

    m_table = new QTableWidget();
    m_table->setItemDelegate(new CellColorDelegate(m_table));
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    root->addWidget(m_table, 1);
    m_status = new QLabel();
    m_status->setWordWrap(true);
    root->addWidget(m_status);

    connect(m_map, &QComboBox::currentIndexChanged, this, [this] { mapChanged(); });
    connect(m_show, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_wot, &QCheckBox::toggled, this, [this] { refresh(); });
}

MapOverlayDlg::Row MapOverlayDlg::addRow(QGridLayout *grid, int row, const QString &title)
{
    Row r;
    r.label = new QLabel(title);
    r.box = new QComboBox();
    r.factor = new QDoubleSpinBox();
    r.factor->setRange(-1e6, 1e6);
    r.factor->setDecimals(6);
    r.factor->setValue(1.0);
    r.factor->setPrefix(QStringLiteral("× "));
    r.factor->setToolTip(tr("Converts the logged unit to the unit of the map"));
    grid->addWidget(r.label, row, 0);
    grid->addWidget(r.box, row, 1);
    grid->addWidget(r.factor, row, 2);
    connect(r.box, &QComboBox::currentIndexChanged, this, [this] {
        if (m_loading) return;
        updateFactor(m_x, unitOf(map().xAxis));
        updateFactor(m_y, unitOf(map().yAxis));
        updateFactor(m_z, unitOf(map()));
        refresh();
    });
    connect(r.factor, &QDoubleSpinBox::valueChanged, this, [this] { if (!m_loading) refresh(); });
    return r;
}

const MapInfo &MapOverlayDlg::map() const
{
    static const MapInfo none;
    const int i = m_map->currentIndex();
    return i >= 0 && i < m_maps.size() ? m_maps[i] : none;
}

bool MapOverlayDlg::openLog(const QString &path, QString *err)
{
    const LogTable log = LogReader::read(path, err);
    if (log.isEmpty()) return false;
    m_log = log;
    m_family = detectFamily(m_log);
    m_pulls = PullDetector::detect(m_log, m_family);
    m_file->setText(tr("%1 — %2 samples, %3 pulls")
                        .arg(QFileInfo(path).fileName()).arg(m_log.rowCount()).arg(m_pulls.size()));
    m_wot->setEnabled(!m_pulls.isEmpty());
    if (m_pulls.isEmpty()) m_wot->setChecked(false);
    fillChannels();
    mapChanged();
    return true;
}

void MapOverlayDlg::fillChannels()
{
    m_entries.clear();
    const auto aliases = ChannelAlias::resolveAll(m_log, m_family);
    QMap<int, QVector<int>> cylinders;               // signal → columns
    for (int c = 1; c < m_log.colCount(); ++c) {
        const AliasMatch a = aliases.value(c, {Signal::Unknown, -1});
        if (a.signal != Signal::Unknown && a.cylIndex > 0) cylinders[int(a.signal)].append(c);
    }
    for (auto it = cylinders.cbegin(); it != cylinders.cend(); ++it)
        if (it->size() > 1)
            m_entries.append({tr("%1 — worst cylinder").arg(signalName(Signal(it.key()))),
                              m_log.columns[it->first()].unitRaw, *it, Signal(it.key())});
    for (int c = 1; c < m_log.colCount(); ++c) {
        const LogColumn &col = m_log.columns[c];
        const AliasMatch a = aliases.value(c, {Signal::Unknown, -1});
        QString label = col.name;
        if (a.signal != Signal::Unknown) label = signalName(a.signal) + QStringLiteral(" — ") + col.name;
        if (!col.unitRaw.isEmpty()) label += QStringLiteral(" [%1]").arg(col.unitRaw);
        m_entries.append({label, col.unitRaw, {c}, a.signal});
    }
    m_loading = true;
    for (Row *r : {&m_x, &m_y, &m_z}) {
        r->factor->setProperty("channel", -2);     // other log, other units
        r->box->clear();
        r->box->addItem(r == &m_z ? tr("(none — count samples only)") : tr("(choose a channel)"), -1);
        for (int i = 0; i < m_entries.size(); ++i) r->box->addItem(m_entries[i].label, i);
    }
    m_loading = false;
}

void MapOverlayDlg::select(Row &row, Signal signal)
{
    int index = 0;
    if (signal != Signal::Unknown)
        for (int i = 0; i < m_entries.size(); ++i)
            if (m_entries[i].signal == signal) { index = i + 1; break; }
    row.box->setCurrentIndex(index);
}

void MapOverlayDlg::updateFactor(Row &row, const QString &mapUnit)
{
    const int i = row.box->currentData().toInt();
    const double f = i >= 0 && i < m_entries.size()
        ? MapOverlay::unitFactor(m_entries[i].unit, mapUnit) : 1.0;
    // Only when the channel changed: a factor typed by the user is kept.
    if (row.factor->property("channel").toInt() == i
        && row.factor->property("unit").toString() == mapUnit) return;
    row.factor->setProperty("channel", i);
    row.factor->setProperty("unit", mapUnit);
    const QSignalBlocker block(row.factor);
    row.factor->setValue(f);
}

void MapOverlayDlg::mapChanged()
{
    if (m_map->currentIndex() < 0 || m_entries.isEmpty()) return;
    const MapInfo &m = map();
    m_loading = true;
    select(m_x, MapOverlay::guessSignal(m.xAxis.inputName, unitOf(m.xAxis)));
    select(m_y, MapOverlay::guessSignal(m.yAxis.inputName, unitOf(m.yAxis)));
    updateFactor(m_x, unitOf(m.xAxis));
    updateFactor(m_y, unitOf(m.yAxis));
    updateFactor(m_z, unitOf(m));
    m_loading = false;
    const bool twoD = mapgrid::rows(m) > 1;
    m_y.label->setVisible(twoD);
    m_y.box->setVisible(twoD);
    m_y.factor->setVisible(twoD);
    refresh();
}

MapOverlay::Channel MapOverlayDlg::channel(const Row &row) const
{
    const int i = row.box->currentData().toInt();
    if (i < 0 || i >= m_entries.size()) return {};
    return {m_entries[i].columns, row.factor->value()};
}

void MapOverlayDlg::refresh()
{
    if (m_loading || m_map->currentIndex() < 0) return;
    const MapInfo &m = map();
    const int cols = mapgrid::columns(m), rows = mapgrid::rows(m);
    const QVector<double> xs = mapgrid::axisValues(m_rom, m.xAxis, cols, m_bo);
    const QVector<double> ys = rows > 1 ? mapgrid::axisValues(m_rom, m.yAxis, rows, m_bo)
                                        : QVector<double>();
    const mapgrid::Grid grid = mapgrid::load(m_rom, m, m_bo);
    const MapOverlay::Channel x = channel(m_x), y = channel(m_y), z = channel(m_z);
    const Show show = z.isValid() ? Show(m_show->currentData().toInt()) : Show::Hits;
    const MapOverlay::Result res = MapOverlay::compute(
        m_log, xs, ys, x, y, z, m_wot->isChecked() ? &m_pulls : nullptr);

    m_table->clear();
    m_table->setRowCount(rows);
    m_table->setColumnCount(cols);
    QStringList head, side;
    for (double v : xs) head << axisText(m.xAxis, v);
    for (int r = 0; r < rows; ++r) side << (r < ys.size() ? axisText(m.yAxis, ys[r]) : QString());
    m_table->setHorizontalHeaderLabels(head);
    m_table->setVerticalHeaderLabels(side);

    if (res.cells.isEmpty()) {
        m_status->setText(tr("Choose the logged channel for each axis."));
        return;
    }
    auto shown = [&](int r, int c) {
        const MapOverlay::Cell &cell = res.at(r, c);
        const double mapValue = grid.isValid() ? grid.at(r, c) : NAN;
        switch (show) {
        case Show::Hits:     return double(cell.count);
        case Show::Mean:     return cell.mean();
        case Show::Min:      return cell.min;
        case Show::Max:      return cell.max;
        case Show::MinusMap: return cell.mean() - mapValue;
        case Show::PercentOfMap: return mapValue != 0.0 ? cell.mean() / mapValue * 100.0 : NAN;
        }
        return 0.0;
    };
    double lo = INFINITY, hi = -INFINITY;
    int hitCells = 0;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            if (!res.at(r, c).count) continue;
            ++hitCells;
            const double v = shown(r, c);
            if (!std::isfinite(v)) continue;
            lo = qMin(lo, v);
            hi = qMax(hi, v);
        }
    // Deviations are coloured around their neutral point, blue below, red above.
    const bool deviation = show == Show::MinusMap || show == Show::PercentOfMap;
    const double neutral = show == Show::PercentOfMap ? 100.0 : 0.0;
    const double reach = qMax(std::fabs(hi - neutral), std::fabs(lo - neutral));

    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            const MapOverlay::Cell &cell = res.at(r, c);
            const QString mapText = grid.isValid() ? (m.hasScaling ? m.scaling.formatValue(grid.at(r, c))
                                                                   : QString::number(grid.at(r, c), 'g', 8))
                                                   : QString();
            auto *item = new QTableWidgetItem();
            item->setTextAlignment(Qt::AlignCenter);
            if (!cell.count) {
                item->setText(QStringLiteral("·"));
                item->setForeground(QColor(0x6e, 0x76, 0x81));
                item->setToolTip(tr("Not reached in this log.\nMap value: %1").arg(mapText));
                m_table->setItem(r, c, item);
                continue;
            }
            const double v = shown(r, c);
            item->setText(!std::isfinite(v) ? QStringLiteral("—")
                : show == Show::Hits ? QString::number(cell.count) : QString::number(v, 'f',
                    std::fabs(hi) >= 1000 || std::fabs(lo) >= 1000 ? 0 : 2));
            if (std::isfinite(v)) {
                QColor bg;
                if (deviation) {
                    const double t = reach > 0 ? (v - neutral) / reach : 0.0;
                    bg = t >= 0 ? QColor(0xda, 0x36, 0x33) : QColor(0x1f, 0x6f, 0xeb);
                    bg.setAlphaF(0.12 + 0.75 * std::fabs(t));
                    item->setForeground(QColor(0xf5, 0xf5, 0xf5));
                } else {
                    bg = heatColor(hi > lo ? (v - lo) / (hi - lo) : 0.5);
                    const int luma = bg.red() * 299 + bg.green() * 587 + bg.blue() * 114;
                    item->setForeground(luma > 100000 ? QColor(0x0d, 0x0d, 0x0d)
                                                      : QColor(0xf5, 0xf5, 0xf5));
                }
                item->setBackground(bg);
            }
            QString tip = tr("%1 samples\nMap value: %2").arg(cell.count).arg(mapText);
            if (z.isValid())
                tip += QLatin1Char('\n')
                    + tr("Average %1\nMinimum %2 at %3 s\nMaximum %4 at %5 s")
                          .arg(cell.mean(), 0, 'f', 3).arg(cell.min, 0, 'f', 3)
                          .arg(cell.timeMin / 1000.0, 0, 'f', 2).arg(cell.max, 0, 'f', 3)
                          .arg(cell.timeMax / 1000.0, 0, 'f', 2);
            item->setToolTip(tip);
            m_table->setItem(r, c, item);
        }
    m_table->horizontalHeader()->setMinimumSectionSize(72);     // header text is styled wider than measured
    m_table->resizeColumnsToContents();

    QString text = tr("%1 samples in %2 of %3 cells.").arg(res.used).arg(hitCells).arg(rows * cols);
    if (res.outside)
        text += QLatin1Char(' ')
            + tr("%1 samples lie beyond the first or last breakpoint and count for the edge cells.")
                  .arg(res.outside);
    // Everything piled up at the rim usually means a wrong unit.
    const bool suspicious = res.used > 0 && res.outside > res.used / 2;
    if (suspicious)
        text += QLatin1Char(' ') + tr("That is more than half — check the channels and factors.");
    m_status->setText(text);
    m_status->setStyleSheet(Theme::css(suspicious
        ? QStringLiteral("color:%1;").arg(QLatin1String(Theme::warning)) : QString()));
}

} // namespace datalog
