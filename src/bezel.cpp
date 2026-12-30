/*
 * This file is part of romHEX14.
 * Copyright (C) 2026 Cristian Tabuyo <contact@romhex14.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "bezel.h"
#include "theme.h"

#include <QAction>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QToolButton>

namespace UI {

void paintRaised(QPainter &p, const QRectF &r, qreal radius, bool strong)
{
    const bool light = Theme::isLight();
    p.save();
    p.setRenderHint(QPainter::Antialiasing);

    // Shadow: a few rings that add up, moved down a little.
    p.setPen(Qt::NoPen);
    const int rings = strong ? 6 : 3;
    const int alpha = light ? (strong ? 5 : 8) : (strong ? 20 : 28);
    for (int i = rings; i >= 1; --i) {
        p.setBrush(QColor(light ? 20 : 0, light ? 26 : 0, light ? 48 : 0, alpha));
        // Hardly any at the top, most of it below.
        const qreal side = i * (strong ? 0.55 : 0.35), down = i * (strong ? 1.1 : 0.8);
        p.drawRoundedRect(r.adjusted(-side, side, side, down), radius + side, radius + side);
    }

    // Edge: lighter where the light comes from.
    QLinearGradient edge(r.topLeft(), r.bottomLeft());
    edge.setColorAt(0, Theme::edgeTop());
    edge.setColorAt(1, Theme::edgeBottom());
    p.setBrush(edge);
    p.drawRoundedRect(r, radius, radius);

    const QRectF in = r.adjusted(1, 1, -1, -1);
    QLinearGradient face(in.topLeft(), in.bottomLeft());
    if (strong) {
        face.setColorAt(0, Theme::surface());
        face.setColorAt(1, Theme::surface());
    } else {
        face.setColorAt(0, Theme::faceTop());
        face.setColorAt(1, Theme::faceBottom());
    }
    p.setBrush(face);
    p.drawRoundedRect(in, radius - 1, radius - 1);
    p.restore();
}

void paintSunken(QPainter &p, const QRectF &r, qreal radius)
{
    const AppColors &c = AppConfig::instance().colors;
    const bool light = Theme::isLight();
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const QColor base = light ? Theme::blend(c.uiText, c.uiBg, 0.075)
                              : Theme::blend(Qt::black, c.uiBg, 0.32);
    QLinearGradient edge(r.topLeft(), r.bottomLeft());
    edge.setColorAt(0, Theme::blend(Qt::black, base, light ? 0.10 : 0.35));
    edge.setColorAt(1, Theme::blend(light ? QColor(Qt::white) : c.uiText, base, light ? 0.6 : 0.10));
    p.setBrush(edge);
    p.drawRoundedRect(r, radius, radius);
    const QRectF in = r.adjusted(0.75, 0.75, -0.75, -0.75);
    QLinearGradient face(in.topLeft(), in.bottomLeft());
    face.setColorAt(0, Theme::blend(Qt::black, base, light ? 0.035 : 0.12));
    face.setColorAt(0.3, base);
    p.setBrush(face);
    p.drawRoundedRect(in, radius - 0.75, radius - 0.75);
    p.restore();
}

// ── GroupedToolBar ──────────────────────────────────────────────────────────
GroupedToolBar::GroupedToolBar(const QString &title, QWidget *parent) : QToolBar(title, parent)
{
    setProperty("grouped", true);
}

void GroupedToolBar::paintEvent(QPaintEvent *e)
{
    QToolBar::paintEvent(e);
    QPainter p(this);
    QRect run;
    auto flush = [&] {
        if (!run.isNull()) paintRaised(p, QRectF(run).adjusted(-3, -2, 3, 2), 9);
        run = QRect();
    };
    for (QAction *a : actions()) {
        QWidget *w = widgetForAction(a);
        if (a->isSeparator() || !qobject_cast<QToolButton *>(w)) { flush(); continue; }
        if (w->isVisible()) run = run.isNull() ? w->geometry() : run.united(w->geometry());
    }
    flush();
}

// ── ControlGroup ────────────────────────────────────────────────────────────
ControlGroup::ControlGroup(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("controlGroup"));
    m_row = new QHBoxLayout(this);
    m_row->setContentsMargins(5, 4, 5, 5);
    m_row->setSpacing(1);
}

void ControlGroup::add(QWidget *w) { m_row->addWidget(w); }

void ControlGroup::addDivider()
{
    auto *line = new QFrame;
    line->setObjectName(QStringLiteral("groupDivider"));
    line->setFixedSize(1, 16);
    m_row->addSpacing(3);
    m_row->addWidget(line);
    m_row->addSpacing(3);
}

void ControlGroup::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    paintRaised(p, QRectF(rect()).adjusted(2, 1.5, -2, -2.5), 8);
}

// ── SegmentBox ──────────────────────────────────────────────────────────────
SegmentBox::SegmentBox(QWidget *parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("segment"));
    m_row = new QHBoxLayout(this);
    m_row->setContentsMargins(3, 3, 3, 3);
    m_row->setSpacing(1);
}

void SegmentBox::add(QWidget *button)
{
    m_row->addWidget(button);
    if (auto *b = qobject_cast<QAbstractButton *>(button))
        connect(b, &QAbstractButton::toggled, this, qOverload<>(&QWidget::update));
}

void SegmentBox::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    paintSunken(p, rect(), 9);
    for (auto *b : findChildren<QAbstractButton *>())
        if (b->isChecked() && b->isVisible()) paintRaised(p, QRectF(b->geometry()), 6.5);
}

// ── TableCard ───────────────────────────────────────────────────────────────
class Corner : public QWidget {
public:
    using QWidget::QWidget;
    QString x, y;
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        QFont f(Theme::uiFamily(), Theme::pt(8));
        p.setFont(f);
        p.setPen(Theme::faint());
        const QFontMetrics fm(f);
        const int edge = height() < 2 * fm.height() + 8 ? 1 : 4;
        const QRect r = rect().adjusted(8, edge, -6, -edge);
        const QString right = QStringLiteral(" \u2192"), down = QStringLiteral(" \u2193");
        if (!x.isEmpty())
            p.drawText(r, Qt::AlignRight | Qt::AlignTop,
                       fm.elidedText(x, Qt::ElideRight, r.width() - fm.horizontalAdvance(right)) + right);
        if (!y.isEmpty())
            p.drawText(r, Qt::AlignLeft | Qt::AlignBottom,
                       fm.elidedText(y, Qt::ElideRight, r.width() - fm.horizontalAdvance(down)) + down);
    }
};

static constexpr int kCardShadow = 7, kCardPad = 6;

TableCard::TableCard(QTableWidget *table, QWidget *parent) : QWidget(parent), m_table(table)
{
    table->setParent(this);
    m_corner = new Corner(table);
    m_corner->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto refit = [this] { fit(); };
    connect(table->horizontalHeader(), &QHeaderView::sectionResized, this, refit);
    connect(table->horizontalHeader(), &QHeaderView::geometriesChanged, this, refit);
    connect(table->verticalHeader(), &QHeaderView::geometriesChanged, this, refit);
}

void TableCard::setAxes(const QString &x, const QString &y)
{
    m_corner->x = x;
    m_corner->y = y;
    m_corner->setToolTip(x + QLatin1Char('\n') + y);
    m_corner->update();
}

void TableCard::fit()
{
    const int frame = 2 * m_table->frameWidth();
    const int left = m_table->verticalHeader()->width(), top = m_table->horizontalHeader()->height();
    const QSize space = size() - QSize(2 * (kCardShadow + kCardPad), 2 * (kCardShadow + kCardPad));
    QSize want(left + m_table->horizontalHeader()->length() + frame,
               top + m_table->verticalHeader()->length() + frame);
    // A scroll bar in one direction takes room from the other.
    const int bar = 12;
    const bool tall = want.height() > space.height(), wide = want.width() > space.width();
    if (tall) want.rwidth() += bar;
    if (wide) want.rheight() += bar;
    want = want.boundedTo(space).expandedTo(QSize(40, 40));
    m_table->setGeometry(QRect(QPoint(kCardShadow + kCardPad, kCardShadow + kCardPad), want));
    m_corner->setGeometry(m_table->frameWidth(), m_table->frameWidth(), left, top);
    m_corner->raise();
    update();
}

void TableCard::paintEvent(QPaintEvent *)
{
    if (!m_table->columnCount()) return;
    QPainter p(this);
    paintRaised(p, QRectF(m_table->geometry()).adjusted(-kCardPad, -kCardPad, kCardPad, kCardPad), 11, true);
}

// ── HeatLegend ──────────────────────────────────────────────────────────────
HeatLegend::HeatLegend(QWidget *parent) : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

static QFont legendFont() { return QFont(Theme::monoFamily(), Theme::pt(9)); }
static constexpr int kLegendBar = 132;

void HeatLegend::setRange(const QString &low, const QString &high)
{
    m_low = low;
    m_high = high;
    updateGeometry();
    update();
}

QSize HeatLegend::sizeHint() const
{
    const QFontMetrics fm(legendFont());
    return { fm.horizontalAdvance(m_low) + fm.horizontalAdvance(m_high) + kLegendBar + 24, fm.height() + 6 };
}

void HeatLegend::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setFont(legendFont());
    p.setPen(AppConfig::instance().colors.uiTextDim);
    p.drawText(rect().adjusted(0, 0, -4, 0), Qt::AlignRight | Qt::AlignVCenter, m_high);
    p.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, m_low);
    const qreal x = p.fontMetrics().horizontalAdvance(m_low) + 8;
    const QRectF bar(x, height() / 2.0 - 4, kLegendBar, 8);
    QLinearGradient g(bar.topLeft(), bar.topRight());
    for (int i = 0; i <= 12; ++i) g.setColorAt(i / 12.0, Theme::heat(i / 12.0));
    p.setPen(QPen(QColor(0, 0, 0, Theme::isLight() ? 28 : 90), 1));
    p.setBrush(g);
    p.drawRoundedRect(bar, 4, 4);
}

// ── SoftTree ────────────────────────────────────────────────────────────────
namespace {
// Name in the text colour, whatever follows two spaces in a quieter one.
class NameDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &idx) const override
    {
        const QString text = idx.data().toString();
        const qsizetype cut = text.indexOf(QLatin1String("  "));
        if (cut <= 0) { QStyledItemDelegate::paint(p, option, idx); return; }
        QStyleOptionViewItem o = option;
        initStyleOption(&o, idx);
        const QWidget *w = o.widget;
        QStyle *style = w->style();
        const QRect r = style->subElementRect(QStyle::SE_ItemViewItemText, &o, w).adjusted(3, 0, -2, 0);
        o.text.clear();
        style->drawControl(QStyle::CE_ItemViewItem, &o, p, w);

        p->save();
        p->setFont(o.font);
        const QString name = text.left(cut), rest = text.mid(cut).trimmed();
        const QFontMetrics fm(o.font);
        const QVariant fg = idx.data(Qt::ForegroundRole);
        const QColor own = fg.isValid() ? fg.value<QBrush>().color() : QColor();
        const AppColors &c = AppConfig::instance().colors;
        p->setPen(own.isValid() && own != c.uiTextDim ? own : c.uiText);
        p->drawText(r, Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(name, Qt::ElideRight, r.width()));
        const int used = fm.horizontalAdvance(name) + 8;
        if (r.width() - used > 24) {
            QFont small = o.font;
            small.setWeight(QFont::Normal);
            p->setFont(small);
            p->setPen(Theme::faint());
            p->drawText(r.adjusted(used, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                        QFontMetrics(small).elidedText(rest.simplified(), Qt::ElideRight, r.width() - used));
        }
        p->restore();
    }
};
} // namespace

SoftTree::SoftTree(QWidget *parent) : QTreeWidget(parent)
{
    setItemDelegateForColumn(0, new NameDelegate(this));
}

void SoftTree::resizeEvent(QResizeEvent *e)
{
    QTreeWidget::resizeEvent(e);
    fit();
}

void SoftTree::fit(const QTreeWidgetItem *widestAddress)
{
    QHeaderView *h = header();
    if (property("nameByHand").toBool() || h->count() < 2 || h->isSectionHidden(1)
        || h->visualIndex(0) != 0 || h->visualIndex(1) != 1) return;
    m_fitting = true;
    if (widestAddress)
        h->resizeSection(1, qMax(sizeHintForIndex(indexFromItem(widestAddress, 1)).width() + Theme::px(6), h->sectionSizeHint(1)));
    h->resizeSection(0, qMax(Theme::px(120), viewport()->width() - h->sectionSize(1)));
    m_fitting = false;
}

void SoftTree::drawRow(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const
{
    const bool selected = selectionModel() && selectionModel()->isSelected(idx);
    const bool hovered = viewport()->underMouse()
        && opt.rect.top() <= viewport()->mapFromGlobal(QCursor::pos()).y()
        && opt.rect.bottom() >= viewport()->mapFromGlobal(QCursor::pos()).y();
    if (selected || hovered) {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(0, opt.rect.top(), viewport()->width(), opt.rect.height()).adjusted(3, 0.5, -3, -0.5);
        p->setPen(Qt::NoPen);
        p->setBrush(selected ? Theme::accentSoft() : Theme::fill(0.045));
        p->drawRoundedRect(r, 6, 6);
        if (selected) {
            p->setBrush(Theme::tone(Theme::Tone::Accent));
            p->drawRoundedRect(QRectF(r.left(), r.center().y() - 7, 3, 14), 1.5, 1.5);
        }
        p->restore();
    }
    QTreeWidget::drawRow(p, opt, idx);
}

void SoftTree::initViewItemOption(QStyleOptionViewItem *option) const
{
    QTreeWidget::initViewItemOption(option);
    // drawRow() marks the selected row: without this the system colour shows
    // through around its arrow.
    option->palette.setColor(QPalette::Highlight, Qt::transparent);
}

} // namespace UI
