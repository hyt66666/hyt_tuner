/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "MapCompareView.h"
#include "bezel.h"
#include "edit/MapGrid.h"
#include "icons.h"
#include "mapcelldelegate.h"
#include "mapvaluecodec.h"
#include "theme.h"

#include <QBoxLayout>
#include <QComboBox>
#include <QEvent>
#include <QHeaderView>
#include <QLabel>
#include <QScrollBar>
#include <QTableWidget>
#include <QToolButton>
#include <cmath>
#include <cstring>

static QString signedPercent(double before, double after)
{
    if (!std::isfinite(before) || !std::isfinite(after) || std::abs(before) < 1e-9) return {};
    const double v = (after - before) / std::abs(before) * 100;
    return (v < 0 ? QStringLiteral("−") : QStringLiteral("+"))
         + QString::number(std::abs(v), 'f', std::abs(v) < 10 ? 1 : 0) + QStringLiteral(" %");
}

static QString axisUnit(const AxisInfo &a)
{
    if (a.hasScaling && !a.scaling.unit.isEmpty()) return a.scaling.unit;
    return a.inputName == QLatin1String("NO_INPUT_QUANTITY") ? QString() : a.inputName;
}

// Headers whose changed breakpoints are framed like changed cells.
class BreakpointHeader : public QHeaderView {
public:
    BreakpointHeader(Qt::Orientation o, QWidget *parent) : QHeaderView(o, parent)
    {
        setSectionsClickable(true);
        setHighlightSections(true);
        setSectionResizeMode(QHeaderView::Fixed);
        setDefaultAlignment(o == Qt::Vertical ? Qt::AlignRight | Qt::AlignVCenter : Qt::AlignCenter);
    }
protected:
    void paintSection(QPainter *p, const QRect &r, int section) const override
    {
        QHeaderView::paintSection(p, r, section);
        const int direction = model()->headerData(section, orientation(), MapCellDelegate::DirectionRole).toInt();
        if (!direction) return;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(QPen(MapCellDelegate::directionColor(direction, false), 1.6));
        p->setBrush(Qt::NoBrush);
        p->drawRoundedRect(QRectF(r).adjusted(1.8, 1.8, -1.8, -1.8), 3.6, 3.6);
        p->restore();
    }
};

// ── Building ────────────────────────────────────────────────────────────────
MapCompareView::MapCompareView(QWidget *parent) : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 8, 10, 6);
    root->setSpacing(6);

    m_bar = new QWidget;
    auto *bar = new QHBoxLayout(m_bar);
    bar->setContentsMargins(0, 0, 0, 0);
    bar->setSpacing(8);
    auto *group = new UI::ControlGroup;
    auto tool = [](const char *icon) {
        auto *b = new QToolButton;
        b->setIcon(Icons::get(QLatin1String(icon)));
        b->setIconSize(QSize(17, 17));
        b->setAutoRaise(true);
        return b;
    };
    m_previous = tool("chevron-left");
    m_next = tool("chevron-right");
    group->add(m_previous);
    group->add(m_next);
    m_pick = new QComboBox;
    m_pick->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_pick->setMinimumContentsLength(16);
    m_pick->setMaxVisibleItems(24);
    auto *group2 = new UI::ControlGroup;
    m_onlyChanges = tool("eye-off");
    m_onlyChanges->setCheckable(true);
    m_onlyChanges->setChecked(true);
    m_open = tool("pencil");
    for (auto *b : {m_onlyChanges, m_open}) b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    group2->add(m_onlyChanges);
    group2->add(m_open);
    bar->addWidget(group);
    bar->addWidget(m_pick, 1);
    bar->addWidget(group2);
    root->addWidget(m_bar);

    m_content = new QWidget;
    auto *content = new QVBoxLayout(m_content);
    content->setContentsMargins(0, 0, 0, 0);
    content->setSpacing(4);
    auto *line = new QHBoxLayout;
    line->setContentsMargins(4, 0, 6, 0);
    m_summary = new QLabel;
    m_summary->setTextFormat(Qt::RichText);
    m_summary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_legend = new UI::HeatLegend;
    line->addWidget(m_summary, 1);
    line->addWidget(m_legend);
    content->addLayout(line);
    m_sides = new QBoxLayout(QBoxLayout::LeftToRight);
    m_sides->setSpacing(8);
    content->addLayout(m_sides, 1);
    for (Side &s : m_side) s = makeSide(m_sides);
    m_cell = new QLabel;
    m_cell->setObjectName(QStringLiteral("hintLine"));
    m_cell->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    content->addWidget(m_cell);
    root->addWidget(m_content, 1);
    m_empty = new QLabel;
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    m_empty->setStyleSheet(Theme::css(QStringLiteral("color:#8b949e;")));
    root->addWidget(m_empty, 1);

    // Whatever happens on one side happens on the other.
    for (int i = 0; i < 2; ++i) {
        QTableWidget *a = m_side[i].table, *b = m_side[1 - i].table;
        connect(a->verticalScrollBar(), &QScrollBar::valueChanged, b->verticalScrollBar(), &QScrollBar::setValue);
        connect(a->horizontalScrollBar(), &QScrollBar::valueChanged, b->horizontalScrollBar(), &QScrollBar::setValue);
        connect(a, &QTableWidget::itemSelectionChanged, this, [this, a, b] {
            a->viewport()->update();
            if (m_syncing) return;
            m_syncing = true;
            b->clearSelection();
            for (const auto &r : a->selectedRanges()) b->setRangeSelected(r, true);
            m_syncing = false;
        });
        connect(a, &QTableWidget::cellEntered, this, &MapCompareView::describeCell);
        connect(a, &QTableWidget::currentCellChanged, this, [this](int r, int c) { describeCell(r, c); });
        connect(a, &QTableWidget::cellDoubleClicked, this, [this] { m_open->click(); });
    }
    connect(m_pick, &QComboBox::activated, this, &MapCompareView::choose);
    connect(m_previous, &QToolButton::clicked, this, [this] { choose(m_c.current - 1); });
    connect(m_next, &QToolButton::clicked, this, [this] { choose(m_c.current + 1); });
    connect(m_onlyChanges, &QToolButton::toggled, this, [this] { fill(); });
    connect(m_open, &QToolButton::clicked, this, [this] {
        if (m_c.current < m_c.maps.size()) emit openRequested(m_c.maps[m_c.current]);
    });
    retranslate();
    setComparison({});
}

MapCompareView::Side MapCompareView::makeSide(QBoxLayout *into)
{
    Side s;
    s.box = new QWidget;
    auto *box = new QVBoxLayout(s.box);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(0);
    auto *head = new QHBoxLayout;
    head->setContentsMargins(6, 0, 6, 0);
    head->setSpacing(8);
    s.title = new QLabel;
    QFont f = s.title->font();
    f.setPointSize(Theme::pt(11));
    f.setWeight(QFont::DemiBold);
    s.title->setFont(f);
    s.note = new QLabel;
    s.note->setTextFormat(Qt::PlainText);
    s.note->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    s.note->setStyleSheet(Theme::css(QStringLiteral("color:#8b949e;")));
    head->addWidget(s.title);
    head->addWidget(s.note, 1);
    box->addLayout(head);

    s.table = new QTableWidget;
    QTableWidget *t = s.table;
    t->setObjectName(QStringLiteral("mapTable"));
    t->setProperty("compact", true);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionMode(QAbstractItemView::ExtendedSelection);
    t->setShowGrid(false);
    t->setFrameShape(QFrame::NoFrame);
    t->setMouseTracking(true);
    t->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    t->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    t->setHorizontalHeader(new BreakpointHeader(Qt::Horizontal, t));
    t->setVerticalHeader(new BreakpointHeader(Qt::Vertical, t));
    t->horizontalHeader()->setMinimumSectionSize(20);
    t->verticalHeader()->setMinimumSectionSize(14);
    auto *cells = new MapCellDelegate(t);
    cells->cellBg = AppConfig::instance().colors.mapCellBg;
    cells->cellText = AppConfig::instance().colors.mapCellText;
    t->setItemDelegate(cells);
    s.card = new UI::TableCard(t);
    s.card->setMinimumSize(120, 80);
    box->addWidget(s.card, 1);
    into->addWidget(s.box, 1);
    return s;
}

void MapCompareView::retranslate()
{
    m_previous->setToolTip(tr("Previous changed map"));
    m_next->setToolTip(tr("Next changed map"));
    m_onlyChanges->setText(tr("Highlight changes"));
    m_onlyChanges->setToolTip(tr("Lets the cells that stayed the same stand back"));
    m_open->setText(tr("Open Map"));
    m_open->setToolTip(tr("Opens this map for editing"));
    m_empty->setText(tr("No known map is different here."));
}

void MapCompareView::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::LanguageChange) { retranslate(); fill(); }
}

// ── Contents ────────────────────────────────────────────────────────────────
void MapCompareView::setComparison(const MapComparison &c)
{
    m_c = c;
    m_pick->clear();
    for (int i = 0; i < c.maps.size(); ++i) {
        const QString text = c.maps[i].description.simplified();
        m_pick->addItem(QStringLiteral("%1/%2   ").arg(i + 1).arg(c.maps.size()) + c.maps[i].name
                        + (text.isEmpty() || text == c.maps[i].name ? QString() : QStringLiteral(" — ") + text));
    }
    showMap(c.current);
}

void MapCompareView::showMap(int index)
{
    const bool any = !m_c.maps.isEmpty();
    m_c.current = any ? qBound(0, index, int(m_c.maps.size()) - 1) : 0;
    m_pick->setCurrentIndex(any ? m_c.current : -1);
    m_bar->setVisible(any);
    m_content->setVisible(any);
    m_empty->setVisible(!any);
    m_previous->setEnabled(m_c.current > 0);
    m_next->setEnabled(m_c.current + 1 < m_c.maps.size());
    fill();
}

void MapCompareView::choose(int index)
{
    if (index < 0 || index >= m_c.maps.size()) return;
    showMap(index);
    emit mapShown(m_c.maps[index]);
}

void MapCompareView::fill()
{
    for (Side &s : m_side) { s.table->clear(); s.table->setRowCount(0); s.table->setColumnCount(0); }
    m_cell->clear();
    m_firstRow = m_firstColumn = -1;
    if (m_c.maps.isEmpty()) return;
    const MapInfo &m = m_c.maps[m_c.current];
    const QByteArray *rom[2] = {&m_c.before, &m_c.after};
    const QString titles[2] = {m_c.leftTitle, m_c.rightTitle}, notes[2] = {m_c.leftNote, m_c.rightNote};
    const bool fits = mapgrid::fits(m_c.before, m) && mapgrid::fits(m_c.after, m);
    m_content->setVisible(fits);
    m_empty->setVisible(!fits);
    if (!fits) return;

    const int rows = mapgrid::rows(m), cols = mapgrid::columns(m), width = mapgrid::cellWidth(m);
    // One scale for both sides, or the same colour would stand for two values.
    mapgrid::Grid grid[2];
    double low = INFINITY, high = -INFINITY;
    for (int i = 0; i < 2; ++i) {
        grid[i] = mapgrid::load(*rom[i], m, m_c.order);
        for (double v : grid[i].v)
            if (std::isfinite(v)) { low = qMin(low, v); high = qMax(high, v); }
    }
    if (!std::isfinite(low)) low = high = 0;
    auto text = [&](double v) {
        CodecResult r;
        r.physicalValue = v;
        return MapValueCodec::formatPhysical(r, m);
    };

    int changed = 0, up = 0, down = 0, lastRow = 0, lastColumn = 0;
    double least = INFINITY, most = -INFINITY;
    m_longest = m_longestX = m_longestY = 1;
    for (int i = 0; i < 2; ++i) {
        Side &s = m_side[i];
        s.title->setText(titles[i]);
        s.note->setText(notes[i]);
        s.note->setToolTip(notes[i]);
        s.table->setUpdatesEnabled(false);
        s.table->setRowCount(rows);
        s.table->setColumnCount(cols);
        // Breakpoints, marked where they moved.
        const AxisInfo *axes[2] = {&m.xAxis, &m.yAxis};
        for (int a = 0; a < 2; ++a) {
            const int n = a ? rows : cols;
            const auto mine = mapgrid::axisValues(*rom[i], *axes[a], n, m_c.order);
            const auto other = mapgrid::axisValues(*rom[1 - i], *axes[a], n, m_c.order);
            for (int k = 0; k < n; ++k) {
                QString label = QString::number(k + 1);
                if (mine.size() > k)
                    label = axes[a]->hasScaling ? axes[a]->scaling.formatValue(mine[k]) : QString::number(mine[k], 'g', 6);
                auto *item = new QTableWidgetItem(label);
                if (mine.size() > k && other.size() > k && mine[k] != other[k]) {
                    const bool grew = i ? mine[k] > other[k] : other[k] > mine[k];
                    item->setData(MapCellDelegate::DirectionRole, grew ? 1 : -1);
                    item->setToolTip(tr("This breakpoint was changed."));
                }
                int &longest = a ? m_longestY : m_longestX;
                longest = qMax(longest, int(item->text().size()));
                if (a) s.table->setVerticalHeaderItem(k, item);
                else s.table->setHorizontalHeaderItem(k, item);
            }
        }
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c) {
                const double was = grid[0].at(r, c), is = grid[1].at(r, c), mine = grid[i].at(r, c);
                const uint32_t at = mapgrid::cellOffset(m, r, c);
                const bool different = std::memcmp(rom[0]->constData() + at, rom[1]->constData() + at, size_t(width));
                const int direction = !different ? 0 : is < was ? -1 : 1;
                auto *item = new QTableWidgetItem(text(mine));
                item->setTextAlignment(Qt::AlignCenter);
                item->setData(Qt::UserRole, high > low && std::isfinite(mine) ? (mine - low) / (high - low) : 0.0);
                item->setData(Qt::UserRole + 1, different);
                item->setData(MapCellDelegate::DirectionRole, direction);
                item->setData(MapCellDelegate::QuietRole, !different && m_onlyChanges->isChecked());
                m_longest = qMax(m_longest, int(item->text().size()));
                if (different && i) {
                    ++changed;
                    (direction < 0 ? down : up)++;
                    if (m_firstRow < 0) { m_firstRow = r; m_firstColumn = c; }
                    lastRow = r;
                    lastColumn = c;
                    if (std::isfinite(was) && std::isfinite(is) && std::abs(was) > 1e-9) {
                        const double pct = (is - was) / std::abs(was) * 100;
                        least = qMin(least, pct);
                        most = qMax(most, pct);
                    }
                }
                s.table->setItem(r, c, item);
            }
        s.card->setAxes(axisUnit(m.xAxis), axisUnit(m.yAxis));
        s.table->setUpdatesEnabled(true);
    }

    auto coloured = [](const QString &t, int direction) {
        return QStringLiteral("<span style=\"color:%1;font-weight:600;\">%2</span>")
            .arg(MapCellDelegate::directionColor(direction, false).name(), t.toHtmlEscaped());
    };
    QStringList parts{changed ? tr("%1 of %2 cells changed").arg(changed).arg(rows * cols)
                              : tr("Only the axis changed")};
    if (up)   parts << coloured(tr("▲ %1 up").arg(up), 1);
    if (down) parts << coloured(tr("▼ %1 down").arg(down), -1);
    if (std::isfinite(least)) {
        const QString a = signedPercent(100, 100 + least), b = signedPercent(100, 100 + most);
        parts << (a == b ? a : a.chopped(2) + QStringLiteral(" … ") + b);
    }
    m_summary->setText(parts.join(QStringLiteral("&nbsp;&nbsp;·&nbsp;&nbsp;")));
    const QString unit = m.hasScaling ? m.scaling.unit : QString();
    m_legend->setRange(text(low), text(high) + (unit.isEmpty() ? QString() : QLatin1Char(' ') + unit));
    m_points = 0;
    arrange();
    if (m_firstRow >= 0) {
        // As many changed cells as possible, but the first one for certain.
        for (Side &s : m_side) {
            s.table->scrollToItem(s.table->item(lastRow, lastColumn));
            s.table->scrollToItem(s.table->item(m_firstRow, m_firstColumn));
        }
        describeCell(m_firstRow, m_firstColumn);
    }
}

void MapCompareView::describeCell(int row, int column)
{
    const auto *was = m_side[0].table->item(row, column), *is = m_side[1].table->item(row, column);
    if (!was || !is) return;
    const MapInfo &m = m_c.maps[m_c.current];
    auto breakpoint = [&](const QTableWidgetItem *item) {
        return item ? item->text() : QString();
    };
    QStringList where;
    if (m_side[1].table->columnCount() > 1 || m_side[1].table->rowCount() == 1)
        where << breakpoint(m_side[1].table->horizontalHeaderItem(column)) + QLatin1Char(' ') + axisUnit(m.xAxis);
    if (m_side[1].table->rowCount() > 1)
        where << breakpoint(m_side[1].table->verticalHeaderItem(row)) + QLatin1Char(' ') + axisUnit(m.yAxis);
    QString text = where.join(QStringLiteral(" × ")).simplified() + QStringLiteral(":  ") + was->text();
    if (is->data(Qt::UserRole + 1).toBool()) {
        const uint32_t at = mapgrid::cellOffset(m, row, column);
        const QString pct = signedPercent(MapValueCodec::decode(m_c.before, at, m, m_c.order).physicalValue,
                                          MapValueCodec::decode(m_c.after, at, m, m_c.order).physicalValue);
        text += QStringLiteral("  →  ") + is->text() + (pct.isEmpty() ? QString() : QStringLiteral("   (%1)").arg(pct));
    } else {
        text += QStringLiteral("   ") + tr("unchanged");
    }
    m_cell->setText(text);
}

// ── Room ────────────────────────────────────────────────────────────────────
static QFont cellFont(int points) { return QFont(Theme::monoFamily(), Theme::pt(points)); }
static int headerHeight(int row) { return qMax(row + 6, 2 * QFontMetrics(QFont(Theme::uiFamily(), Theme::pt(8))).height() + 2); }
static constexpr int kSmallest = 8;
// Room for that many digits. Changed cells are bold, so that is what is measured,
// and as one string: rounding a single digit adds up over a whole number.
static int digitsWidth(int points, int digits)
{
    QFont font = cellFont(points);
    font.setBold(true);
    return int(std::ceil(QFontMetricsF(font).horizontalAdvance(QString(digits, QLatin1Char('0')))));
}
static int rowPadding(int points) { return points > 9 ? 12 : points > 8 ? 6 : 3; }

QSize MapCompareView::tableSize(int points) const
{
    const QFontMetrics fm(cellFont(points));
    const int column = digitsWidth(points, qMax(m_longest, m_longestX)) + 16, row = fm.height() + rowPadding(points);
    return { digitsWidth(points, m_longestY) + 20 + column * m_side[0].table->columnCount() + 18,
             headerHeight(row) + row * m_side[0].table->rowCount() + 18 };
}

void MapCompareView::setTextSize(int points)
{
    if (points == m_points) return;
    m_points = points;
    const QFontMetrics fm(cellFont(points));
    const int row = fm.height() + rowPadding(points);
    for (Side &s : m_side) {
        // The style sheet of the application would win over setFont().
        s.table->setStyleSheet(QStringLiteral("QTableWidget { font-family:'%1'; font-size:%2pt; }")
                                   .arg(Theme::monoFamily()).arg(Theme::pt(points)));
        for (QHeaderView *h : {s.table->horizontalHeader(), s.table->verticalHeader()})
            h->setStyleSheet(QStringLiteral("QHeaderView::section { font-size:%1pt; padding:1px 4px; }").arg(Theme::pt(points)));
        s.table->horizontalHeader()->setFixedHeight(headerHeight(row));
        s.table->horizontalHeader()->setDefaultSectionSize(digitsWidth(points, qMax(m_longest, m_longestX)) + 16);
        s.table->verticalHeader()->setDefaultSectionSize(row);
        s.table->verticalHeader()->setFixedWidth(digitsWidth(points, m_longestY) + 20);
        s.card->fit();
    }
}

void MapCompareView::arrange()
{
    if (m_c.maps.isEmpty() || !m_side[0].table->columnCount() || !isVisible()) return;
    const auto style = width() < Theme::px(560) ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon;
    for (auto *b : {m_onlyChanges, m_open}) b->setToolButtonStyle(style);
    m_legend->setVisible(width() - 60 > m_legend->sizeHint().width() + m_summary->sizeHint().width());
    const int head = m_side[0].title->sizeHint().height();
    const QSize room(width() - 24, height() - m_bar->sizeHint().height() - m_summary->sizeHint().height()
                                       - m_cell->sizeHint().height() - 36);
    // The largest text with which both maps can be seen as a whole; next to
    // each other if possible, since that is easier to compare.
    auto visible = [&](const QSize &need, bool beside) {
        const double w = beside ? room.width() / 2.0 - 4 : room.width();
        const double h = beside ? room.height() - head : room.height() / 2.0 - head - 4;
        return qMin(1.0, w / need.width()) * qMin(1.0, h / need.height());
    };
    int points = 11;
    bool beside = true;
    double best = 0;
    for (int p = 11; p >= kSmallest; --p) {
        const QSize need = tableSize(p);
        const double a = visible(need, true), b = visible(need, false);
        if (qMax(a, b) > best + 1e-6) { best = qMax(a, b); points = p; beside = a >= b; }
        if (best >= 1) break;
    }
    if (best < 1) {
        // Something has to be scrolled anyway: then rather with readable text.
        const QSize need = tableSize(points = qMax(points, kSmallest + 1));
        beside = visible(need, true) >= visible(need, false) * 0.9;
    }
    m_sides->setDirection(beside ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    setTextSize(points);
}
