/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "HistoryPanel.h"
#include "bezel.h"
#include "edit/MapGrid.h"
#include "icons.h"
#include "project.h"
#include "theme.h"
#include "uiwidgets.h"

#include <QButtonGroup>
#include <QFileDialog>
#include <QFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

namespace {

enum Role {
    IndexRole = Qt::UserRole,              // of RomHistory
    DayRole,                               // text of a line between two days
    NameRole, TitleRole, DetailRole, TimeRole, KindRole, NewestRole, FirstRole,
};

// One line per version, tied together by a rail on the left.
class VersionDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &i) const override
    {
        return {Theme::px(200), i.data(DayRole).isValid() ? Theme::px(28) : Theme::px(48)};
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &i) const override
    {
        const AppColors &c = AppConfig::instance().colors;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QRectF r = opt.rect;
        const qreal rail = r.left() + 18;
        QFont small = opt.font;
        small.setPointSizeF(opt.font.pointSizeF() * 0.88);

        if (i.data(DayRole).isValid()) {
            small.setWeight(QFont::DemiBold);
            p->setFont(small);
            p->setPen(c.uiTextDim);
            p->drawText(r.adjusted(10, 4, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, i.data(DayRole).toString());
            p->restore();
            return;
        }

        const bool selected = opt.state & QStyle::State_Selected;
        if (selected || (opt.state & QStyle::State_MouseOver)) {
            p->setPen(Qt::NoPen);
            p->setBrush(selected ? Theme::accentSoft() : Theme::fill(0.045));
            p->drawRoundedRect(r.adjusted(4, 1, -4, -1), 7, 7);
        }

        const bool newest = i.data(NewestRole).toBool(), first = i.data(FirstRole).toBool();
        const QString name = i.data(NameRole).toString();
        const auto kind = RomHistory::Kind(i.data(KindRole).toInt());
        const QColor accent = Theme::tone(Theme::Tone::Accent);
        const QPointF dot(rail, r.top() + Theme::px(17));
        p->setPen(QPen(Theme::blend(c.uiText, c.uiPanel, 0.16), 1.5));
        const auto above = i.sibling(i.row() - 1, 0), below = i.sibling(i.row() + 1, 0);
        if (!newest && above.isValid() && !above.data(DayRole).isValid())
            p->drawLine(QPointF(rail, r.top()), QPointF(rail, dot.y() - 8));
        if (!first && below.isValid() && !below.data(DayRole).isValid())
            p->drawLine(QPointF(rail, dot.y() + 8), QPointF(rail, r.bottom() + 1));
        const char *icon = kind == RomHistory::Kind::GoBack ? "history"
                         : kind == RomHistory::Kind::Undo ? "undo-2" : nullptr;
        if (icon && !newest) {
            p->drawPixmap(QRectF(dot.x() - 6.5, dot.y() - 6.5, 13, 13),
                          Icons::pixmap(QLatin1String(icon), 13, Icons::Tint::Dim), QRectF());
        } else {
            const bool filled = newest || !name.isEmpty();
            if (newest) {
                p->setPen(Qt::NoPen);
                p->setBrush(Theme::blend(accent, c.uiPanel, 0.22));
                p->drawEllipse(dot, 7.5, 7.5);
            }
            p->setPen(QPen(filled ? accent : Theme::faint(), 1.6));
            p->setBrush(filled ? QBrush(accent) : QBrush(Theme::surface()));
            p->drawEllipse(dot, 3.6, 3.6);
        }

        const qreal left = rail + 16, right = r.right() - 14;
        const qreal line1 = r.top() + Theme::px(8), line2 = r.top() + Theme::px(26), h = Theme::px(18);
        p->setFont(small);
        const QString time = i.data(TimeRole).toString();
        const qreal timeWidth = QFontMetricsF(small).horizontalAdvance(time);
        p->setPen(c.uiTextDim);
        p->drawText(QRectF(right - timeWidth - 1, line1, timeWidth + 2, h), Qt::AlignRight | Qt::AlignVCenter, time);

        qreal x = left;
        const qreal end = right - timeWidth - 10;
        QFont strong = opt.font;
        strong.setWeight(QFont::Medium);
        const QFontMetricsF fm(strong);
        if (!name.isEmpty()) {
            const QString text = fm.elidedText(name, Qt::ElideRight, qMax<qreal>(30, (end - x) * 0.7 - 14));
            const QRectF chip(x, line1 + 0.5, fm.horizontalAdvance(text) + 14, h - 1);
            p->setPen(Qt::NoPen);
            p->setBrush(Theme::blend(accent, selected ? c.uiPanel : Theme::surface(), 0.18));
            p->drawRoundedRect(chip, 5, 5);
            p->setFont(strong);
            p->setPen(accent);
            p->drawText(chip, Qt::AlignCenter, text);
            x = chip.right() + 7;
        }
        p->setFont(strong);
        p->setPen(c.uiText);
        p->drawText(QRectF(x, line1, end - x, h), Qt::AlignVCenter | Qt::AlignLeft,
                    fm.elidedText(i.data(TitleRole).toString(), Qt::ElideRight, end - x));
        p->setFont(small);
        p->setPen(c.uiTextDim);
        p->drawText(QRectF(left, line2, right - left, h), Qt::AlignVCenter | Qt::AlignLeft,
                    QFontMetricsF(small).elidedText(i.data(DetailRole).toString(), Qt::ElideRight, right - left));
        p->restore();
    }
};

// A name may use the columns next to it as long as they are empty.
class WideNameDelegate : public QStyledItemDelegate {
public:
    WideNameDelegate(QAbstractItemDelegate *painter, QTreeWidget *tree)
        : QStyledItemDelegate(tree), m_painter(painter), m_tree(tree) {}
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &i) const override
    {
        QStyleOptionViewItem o = option;
        for (int c = 1; c < i.model()->columnCount(i.parent()); ++c) {
            if (!i.sibling(i.row(), c).data().toString().isEmpty()) break;
            o.rect.setRight(o.rect.right() + m_tree->columnWidth(c));
        }
        m_painter->paint(p, o, i);
    }
private:
    QAbstractItemDelegate *m_painter;
    QTreeWidget *m_tree;
};

QString percent(double v)
{
    const double a = std::abs(v);
    return (v < 0 ? QStringLiteral("−") : QStringLiteral("+"))
         + QString::number(a, 'f', a < 10 ? (a < 0.1 && a > 0 ? 2 : 1) : 0) + QStringLiteral(" %");
}

QString hex(const QByteArray &b)
{
    if (b.isEmpty()) return QStringLiteral("—");
    return QString::fromLatin1(b.left(8).toHex(' ').toUpper()) + (b.size() > 8 ? QStringLiteral(" …") : QString());
}

// As in the headers of the map editor.
QString breakpoint(const AxisInfo &axis, double v)
{
    return axis.hasScaling ? axis.scaling.formatValue(v) : QString::number(v, 'g', 6);
}

} // namespace

// ── Building ────────────────────────────────────────────────────────────────
HistoryPanel::HistoryPanel(QWidget *parent) : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(8);

    auto *top = new QHBoxLayout;
    top->setSpacing(6);
    m_search = new QLineEdit;
    m_search->setClearButtonEnabled(true);
    m_search->addAction(Icons::get(QStringLiteral("search"), Icons::Tint::Faint), QLineEdit::LeadingPosition);
    m_onlyNamed = new QToolButton;
    m_onlyNamed->setCheckable(true);
    m_onlyNamed->setIcon(Icons::get(QStringLiteral("tag")));
    top->addWidget(m_search, 1);
    top->addWidget(m_onlyNamed);
    root->addLayout(top);

    auto *split = new QSplitter(Qt::Vertical);
    split->setChildrenCollapsible(false);
    root->addWidget(split, 1);

    m_list = new QListWidget;
    m_list->setObjectName(QStringLiteral("historyList"));
    m_list->setItemDelegate(new VersionDelegate(m_list));
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setMouseTracking(true);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    split->addWidget(m_list);

    auto *lower = new QWidget;
    auto *box = new QVBoxLayout(lower);
    box->setContentsMargins(0, 4, 0, 0);
    box->setSpacing(6);
    m_title = new QLabel;
    m_title->setTextFormat(Qt::PlainText);
    m_title->setWordWrap(true);
    QFont f = m_title->font();
    f.setPointSize(Theme::pt(11));
    f.setWeight(QFont::DemiBold);
    m_title->setFont(f);
    m_subtitle = new QLabel;
    m_subtitle->setTextFormat(Qt::PlainText);
    m_subtitle->setWordWrap(true);
    m_subtitle->setStyleSheet(Theme::css(QStringLiteral("color:#8b949e;")));
    box->addWidget(m_title);
    box->addWidget(m_subtitle);

    auto *segments = new UI::SegmentBox;
    m_modes = new QButtonGroup(this);
    for (int i = 0; i < 3; ++i) {
        auto *b = new QToolButton;
        b->setCheckable(true);
        m_modes->addButton(b, i);
        segments->add(b);
    }
    m_modes->button(0)->setChecked(true);
    auto *segmentRow = new QHBoxLayout;
    segmentRow->addWidget(segments);
    segmentRow->addStretch();
    box->addLayout(segmentRow);

    m_changes = new UI::SoftTree;
    m_changes->setObjectName(QStringLiteral("historyChanges"));
    m_changes->setColumnCount(4);
    m_changes->setIndentation(16);
    m_changes->setItemDelegateForColumn(0, new WideNameDelegate(m_changes->itemDelegateForColumn(0), m_changes));
    m_changes->setProperty("nameByHand", true);
    m_changes->setUniformRowHeights(true);
    m_changes->setContextMenuPolicy(Qt::CustomContextMenu);
    m_changes->header()->setStretchLastSection(false);
    m_changes->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_changes->header()->setMinimumSectionSize(Theme::px(44));
    box->addWidget(m_changes, 1);
    m_hint = new QLabel;
    m_hint->setWordWrap(true);
    m_hint->setAlignment(Qt::AlignCenter);
    m_hint->setStyleSheet(Theme::css(QStringLiteral("color:#8b949e;")));
    box->addWidget(m_hint, 1);
    split->addWidget(lower);
    split->setStretchFactor(0, 5);
    split->setStretchFactor(1, 4);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(6);
    m_back = UI::makePrimaryButton(QString());
    m_back->setIcon(Icons::get(QStringLiteral("history"), Icons::Tint::OnAccent));
    m_name = new QPushButton;
    m_name->setIcon(Icons::get(QStringLiteral("tag")));
    m_more = new QToolButton;
    m_more->setPopupMode(QToolButton::InstantPopup);
    m_more->setToolButtonStyle(Qt::ToolButtonTextOnly);
    auto *menu = new QMenu(m_more);
    m_more->setMenu(menu);
    actions->addWidget(m_back, 1);
    actions->addWidget(m_name);
    actions->addWidget(m_more);
    root->addLayout(actions);

    connect(menu, &QMenu::aboutToShow, this, [this, menu] { menu->clear(); fillMenu(menu); });
    connect(m_search, &QLineEdit::textChanged, this, &HistoryPanel::refresh);
    connect(m_onlyNamed, &QToolButton::toggled, this, &HistoryPanel::refresh);
    connect(m_modes, &QButtonGroup::idClicked, this, [this](int id) {
        setCompare(Compare(id));
        showComparison(true);
    });
    connect(m_back, &QPushButton::clicked, this, &HistoryPanel::goBack);
    connect(m_name, &QPushButton::clicked, this, &HistoryPanel::rename);
    connect(m_list, &QListWidget::currentItemChanged, this, [this] {
        if (m_filling) return;
        const int i = selected();
        m_followNewest = m_project && i == m_project->history().size() - 1;
        m_shownId = m_project && i >= 0 ? m_project->history().at(i).id : 0;
        showDetails();
        if (m_list->hasFocus()) showComparison(true);
    });
    connect(m_list, &QListWidget::itemClicked, this, [this] { showComparison(true); });
    connect(m_changes, &QTreeWidget::currentItemChanged, this, [this] {
        if (m_changes->hasFocus()) showComparison(true);
    });
    connect(m_changes, &QTreeWidget::itemClicked, this, [this] { showComparison(true); });
    connect(m_list, &QListWidget::customContextMenuRequested, this, [this](const QPoint &at) {
        if (!m_list->itemAt(at) || selected() < -1) return;
        QMenu menu(this);
        fillMenu(&menu);
        menu.exec(m_list->viewport()->mapToGlobal(at));
    });
    connect(m_changes, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) {
        if (!m_project) return;
        if (const auto *map = mapAt(item)) emit mapRequested(map->map, m_project);
        else if (item->data(0, Qt::UserRole + 1).isValid())
            emit offsetRequested(m_project, item->data(0, Qt::UserRole + 1).toUInt());
    });
    connect(m_changes, &QTreeWidget::itemExpanded, this, &HistoryPanel::fitColumns);
    connect(m_changes, &QTreeWidget::itemCollapsed, this, &HistoryPanel::fitColumns);
    connect(m_changes, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &at) {
        const auto *map = mapAt(m_changes->itemAt(at));
        if (!map) return;
        const MapInfo info = map->map;
        QMenu menu(this);
        menu.addAction(tr("Open Map"), this, [this, info] { emit mapRequested(info, m_project); });
        QAction *back = menu.addAction(tr("Take Only This Map Back to This Version"), this,
                                       &HistoryPanel::restoreSelectedMap);
        back->setEnabled(selected() < m_project->history().size() - 1);
        menu.exec(m_changes->viewport()->mapToGlobal(at));
    });
    retranslate();
    refresh();
}

void HistoryPanel::retranslate()
{
    m_search->setPlaceholderText(tr("Search changes, maps, versions"));
    m_onlyNamed->setToolTip(tr("Show only versions with a name"));
    m_modes->button(0)->setText(tr("This change"));
    m_list->setToolTip(tr("Click a version to see its maps before and after the change"));
    m_modes->button(0)->setToolTip(tr("What was changed in this step"));
    m_modes->button(1)->setText(tr("To now"));
    m_modes->button(1)->setToolTip(tr("What has become different between this version and now"));
    m_modes->button(2)->setText(tr("To original"));
    m_modes->button(2)->setToolTip(tr("Everything this version changes in the original ROM"));
    m_back->setText(tr("Go Back to This Version"));
    m_back->setToolTip(tr("Nothing is lost: the way back is recorded too, and Ctrl+Z undoes it."));
    m_name->setText(tr("Name…"));
    m_name->setToolTip(tr("Give this version a name to find it again. Named versions are never cleaned up."));
    m_more->setText(tr("More"));
}

void HistoryPanel::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::LanguageChange) { retranslate(); refresh(); }
}

void HistoryPanel::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    if (m_dirty) refresh();
}

void HistoryPanel::setProject(Project *project)
{
    if (m_project == project) return;
    if (m_project) m_project->disconnect(this);
    m_project = project;
    m_followNewest = true;
    if (project) {
        connect(project, &Project::historyChanged, this, &HistoryPanel::refresh);
        connect(project, &QObject::destroyed, this, [this] { m_project = nullptr; refresh(); });
    }
    refresh();
}

// ── List ────────────────────────────────────────────────────────────────────
int HistoryPanel::selected() const
{
    const auto *item = m_list->currentItem();
    const QVariant v = item ? item->data(IndexRole) : QVariant();
    return v.isValid() ? v.toInt() : -2;
}

void HistoryPanel::select(int index)
{
    for (int i = 0; i < m_list->count(); ++i) {
        const QVariant v = m_list->item(i)->data(IndexRole);
        if (v.isValid() && v.toInt() == index) { m_list->setCurrentRow(i); return; }
    }
}

QString HistoryPanel::describe(int index) const
{
    const RomHistory &h = m_project->history();
    if (index < 0) return tr("Where the log begins");
    const auto &e = h.at(index);
    switch (e.kind) {
    case RomHistory::Kind::Undo: return e.title.isEmpty() ? tr("Undone") : tr("Undone: %1").arg(e.title);
    case RomHistory::Kind::Redo: return e.title.isEmpty() ? tr("Redone") : tr("Redone: %1").arg(e.title);
    default: return e.title;
    }
}

void HistoryPanel::refresh()
{
    m_dirty = !isVisible();
    if (m_dirty) return;
    m_filling = true;
    const int scroll = m_list->verticalScrollBar()->value();
    m_list->clear();
    const bool any = m_project && m_project->history().isStarted();
    int current = -1;
    if (any) {
        const RomHistory &h = m_project->history();
        const QString wanted = m_search->text().trimmed();
        const QDate today = QDate::currentDate();
        QDate day;
        for (int i = h.size() - 1; i >= -1; --i) {
            const QString name = h.name(i), title = describe(i);
            if (m_onlyNamed->isChecked() && name.isEmpty()) continue;
            const auto *e = i < 0 ? nullptr : &h.at(i);
            const QString number = e ? QStringLiteral("#%1").arg(e->id) : QString();
            if (!wanted.isEmpty() && !name.contains(wanted, Qt::CaseInsensitive)
                && !title.contains(wanted, Qt::CaseInsensitive) && number != wanted
                && !(e && e->maps.join(QLatin1Char('\n')).contains(wanted, Qt::CaseInsensitive)))
                continue;

            const QDateTime time = e ? e->lastTime : h.firstTime();
            if (time.date() != day) {
                day = time.date();
                auto *line = new QListWidgetItem(m_list);
                line->setFlags(Qt::NoItemFlags);
                line->setData(DayRole, day == today ? tr("Today") : day == today.addDays(-1) ? tr("Yesterday")
                                       : day.toString(QStringLiteral("yyyy-MM-dd")));
            }
            QStringList detail;
            if (e) {
                detail << number;
                if (e->mapCount == 1) detail << e->maps.value(0);
                else if (e->mapCount > 1) detail << tr("%1 and %2 more maps").arg(e->maps.value(0)).arg(e->mapCount - 1);
                else if (e->bytes) detail << tr("%1 bytes").arg(e->bytes);
                if (e->steps > 1) detail << tr("%1 steps").arg(e->steps);
            } else {
                detail << (h.state(-1) == m_project->originalData ? tr("the original ROM") : tr("oldest known version"));
            }
            auto *item = new QListWidgetItem(m_list);
            item->setData(IndexRole, i);
            item->setData(NameRole, name);
            item->setData(TitleRole, title);
            item->setData(DetailRole, detail.join(QStringLiteral("  ·  ")));
            item->setData(TimeRole, i == h.size() - 1 ? tr("now") + time.toString(QStringLiteral("  HH:mm"))
                                                      : time.toString(QStringLiteral("HH:mm")));
            item->setData(KindRole, int(e ? e->kind : RomHistory::Kind::Edit));
            item->setData(NewestRole, i == h.size() - 1);
            item->setData(FirstRole, i < 0);
            item->setData(Qt::AccessibleTextRole, QStringList{name, title, detail.join(QLatin1String(", "))}.join(QLatin1Char(' ')));
            if (m_followNewest ? i == h.size() - 1 : (e ? e->id : 0) == m_shownId) current = m_list->count() - 1;
        }
    }
    m_search->setEnabled(any);
    m_onlyNamed->setEnabled(any);
    m_list->setCurrentRow(current);
    if (m_followNewest) m_list->scrollToTop();
    else m_list->verticalScrollBar()->setValue(scroll);
    m_filling = false;
    showDetails();
}

// ── What is different ───────────────────────────────────────────────────────
void HistoryPanel::setCompare(Compare what)
{
    m_compare = what;
    m_modes->button(int(what))->setChecked(true);
    showDetails();
}

const mapchanges::Map *HistoryPanel::mapAt(const QTreeWidgetItem *item) const
{
    while (item && item->parent()) item = item->parent();
    const QVariant v = item ? item->data(0, Qt::UserRole) : QVariant();
    return v.isValid() && v.toInt() < m_result.maps.size() ? &m_result.maps[v.toInt()] : nullptr;
}

void HistoryPanel::showDetails()
{
    // Whatever way this ends, the compared maps follow.
    const auto follow = qScopeGuard([this] { showComparison(false); });
    m_comparison = {};
    m_changes->clear();
    m_result = {};
    const int i = selected();
    const bool any = m_project && i > -2;
    const int newest = m_project ? m_project->history().size() - 1 : -1;
    m_back->setEnabled(any && i < newest);
    m_name->setEnabled(any);
    m_more->setEnabled(any);
    for (QAbstractButton *b : m_modes->buttons()) b->setEnabled(any);
    m_title->setVisible(any);
    m_subtitle->setVisible(any);
    auto hint = [this](const QString &text) {
        m_hint->setText(text);
        m_hint->setVisible(!text.isEmpty());
        m_changes->setVisible(text.isEmpty());
    };
    if (!any) {
        hint(!m_project ? tr("Open a project to see its changes.")
             : m_list->count() ? tr("Select a version.") : tr("Nothing found."));
        return;
    }

    const RomHistory &h = m_project->history();
    const QByteArray version = h.state(i);
    QByteArray before, after;
    QString left = tr("Before"), right = tr("After");
    switch (m_compare) {
    case Compare::Step:
        before = i < 0 ? version : h.state(i - 1);
        after = version;
        break;
    case Compare::Now:
        before = version;
        after = h.tip();
        left = tr("Then");
        right = tr("Now");
        break;
    case Compare::Original:
        before = m_project->originalData;
        after = version;
        left = tr("Original");
        right = tr("Then");
        break;
    }
    m_result = mapchanges::compare(before, after, m_project->maps, m_project->autoDetectedMaps, m_project->byteOrder);

    m_comparison.before = before;
    m_comparison.after = after;
    m_comparison.order = m_project->byteOrder;
    m_comparison.leftTitle = left;
    m_comparison.rightTitle = right;
    auto label = [&](int k) {
        const QString own = h.name(k);
        const QDateTime time = k < 0 ? h.firstTime() : h.at(k).lastTime;
        return (k < 0 ? describe(k) : QStringLiteral("#%1").arg(h.at(k).id))
             + (own.isEmpty() ? QString() : QLatin1Char(' ') + own)
             + time.toString(QStringLiteral("  ·  MM-dd HH:mm"));
    };
    m_comparison.leftNote = m_compare == Compare::Step ? label(qMax(-1, i - 1))
                          : m_compare == Compare::Now ? label(i) : QString();
    m_comparison.rightNote = label(m_compare == Compare::Now ? newest : i);
    for (const auto &m : m_result.maps)
        if (!m_comparison.maps.contains(m.map)) m_comparison.maps.append(m.map);

    const QString name = h.name(i);
    m_title->setText(name.isEmpty() ? describe(i) : name + QStringLiteral(" — ") + describe(i));
    QStringList info{(i < 0 ? h.firstTime() : h.at(i).lastTime).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))};
    if (i >= 0) info.prepend(QStringLiteral("#%1").arg(h.at(i).id));
    if (!m_result.maps.isEmpty()) info << tr("%1 maps").arg(m_result.maps.size());
    info << tr("%1 bytes").arg(m_result.bytes);
    m_subtitle->setText(info.join(QStringLiteral("  ·  ")));

    if (!m_result.bytes) {
        hint(m_compare == Compare::Now ? (i == newest ? tr("This is the current version.") : tr("The same as now."))
             : m_compare == Compare::Original ? tr("The same as the original ROM.")
             : i < 0 ? (newest < 0 ? tr("Every change from here on appears in this list.") : tr("The log begins here."))
                     : tr("No value changed in this step."));
        return;
    }
    hint({});
    m_changes->setHeaderLabels({tr("Map"), left, right, tr("Change")});
    for (int c = 1; c < 4; ++c) m_changes->headerItem()->setTextAlignment(c, Qt::AlignRight | Qt::AlignVCenter);

    m_changes->setUpdatesEnabled(false);
    auto numeric = [](QTreeWidgetItem *item) {
        for (int c = 1; c < 4; ++c) item->setTextAlignment(c, Qt::AlignRight | Qt::AlignVCenter);
    };
    const QColor up = Theme::tone(Theme::Tone::Attention), down = Theme::tone(Theme::Tone::Accent);
    constexpr int kMaxMaps = 500, kMaxOther = 200;
    for (int k = 0; k < m_result.maps.size() && k < kMaxMaps; ++k) {
        const mapchanges::Map &m = m_result.maps[k];
        auto *row = new QTreeWidgetItem(m_changes);
        numeric(row);
        row->setData(0, Qt::UserRole, k);
        const QString suffix = m.part == mapchanges::Part::XAxis ? tr(" (X axis)")
                             : m.part == mapchanges::Part::YAxis ? tr(" (Y axis)") : QString();
        row->setText(0, m.map.name + suffix);
        row->setToolTip(0, m.map.description.isEmpty() ? m.map.name : m.map.name + QLatin1Char('\n') + m.map.description);
        const bool single = m.changed == 1 && m.cells.size() == 1;
        if (single) {
            row->setText(1, m.cells[0].beforeText);
            row->setText(2, m.cells[0].afterText);
        } else {
            // Two spaces: the tree shows what follows as a note.
            row->setText(0, row->text(0) + QStringLiteral("  ") + tr("%1 cells").arg(m.changed));
        }
        if (m.hasPercent) {
            const QString lo = percent(m.low), hi = percent(m.high);
            row->setText(3, lo == hi ? lo : lo.chopped(2) + QStringLiteral(" … ") + hi);
            if (m.low >= 0) row->setForeground(3, up);
            else if (m.high <= 0) row->setForeground(3, down);
        }

        QVector<double> xs, ys;
        const int cols = mapgrid::columns(m.map), rows = mapgrid::rows(m.map);
        if (m.part == mapchanges::Part::Values) {
            xs = mapgrid::axisValues(after, m.map.xAxis, cols, m_project->byteOrder);
            ys = mapgrid::axisValues(after, m.map.yAxis, rows, m_project->byteOrder);
        }
        const QString unit = (m.part == mapchanges::Part::XAxis ? m.map.xAxis.scaling
                              : m.part == mapchanges::Part::YAxis ? m.map.yAxis.scaling : m.map.scaling).unit;
        if (!unit.isEmpty()) row->setToolTip(2, unit);
        for (const mapchanges::Cell &cell : m.cells) {
            auto *line = new QTreeWidgetItem(row);
            numeric(line);
            QStringList where;
            if (cols > 1 || rows == 1) where << (xs.size() > cell.col ? breakpoint(m.map.xAxis, xs[cell.col]) : tr("column %1").arg(cell.col + 1));
            if (rows > 1) where << (ys.size() > cell.row ? breakpoint(m.map.yAxis, ys[cell.row]) : tr("row %1").arg(cell.row + 1));
            line->setText(0, where.join(QStringLiteral(" × ")));
            line->setToolTip(0, tr("Column %1, row %2").arg(cell.col + 1).arg(cell.row + 1));
            line->setText(1, cell.beforeText);
            line->setText(2, cell.afterText);
            const double delta = cell.after - cell.before;
            if (std::isfinite(delta)) {
                line->setText(3, std::abs(cell.before) > 1e-9 ? percent(delta / std::abs(cell.before) * 100)
                                                              : (delta < 0 ? QString() : QStringLiteral("+")) + QString::number(delta, 'g', 3));
                line->setForeground(3, delta < 0 ? down : up);
            }
        }
        if (m.changed > m.cells.size())
            (new QTreeWidgetItem(row))->setText(0, tr("… and %1 more").arg(m.changed - m.cells.size()));
    }
    if (m_result.maps.size() > kMaxMaps)
        (new QTreeWidgetItem(m_changes))->setText(0, tr("… and %1 more").arg(m_result.maps.size() - kMaxMaps));
    if (!m_result.other.isEmpty()) {
        auto *group = new QTreeWidgetItem(m_changes);
        numeric(group);
        group->setText(0, tr("Outside the known maps") + QStringLiteral("  ")
                              + tr("%1 places").arg(m_result.other.size()));
        group->setToolTip(0, tr("Checksums, for example, or data nobody has a definition for."));
        for (int k = 0; k < m_result.other.size() && k < kMaxOther; ++k) {
            const auto &o = m_result.other[k];
            auto *line = new QTreeWidgetItem(group);
            numeric(line);
            line->setText(0, QStringLiteral("0x%1").arg(o.offset, 6, 16, QLatin1Char('0')).toUpper().replace(QLatin1String("0X"), QLatin1String("0x")));
            line->setData(0, Qt::UserRole + 1, o.offset);
            line->setText(1, hex(o.before));
            line->setText(2, hex(o.after));
        }
        if (m_result.other.size() > kMaxOther)
            (new QTreeWidgetItem(group))->setText(0, tr("… and %1 more").arg(m_result.other.size() - kMaxOther));
    }
    if (m_changes->topLevelItemCount() == 1) m_changes->topLevelItem(0)->setExpanded(true);
    fitColumns();
    m_changes->setUpdatesEnabled(true);
}

void HistoryPanel::showComparison(bool open)
{
    if (const auto *map = mapAt(m_changes->currentItem()))
        m_comparison.current = int(m_comparison.maps.indexOf(map->map));
    emit comparisonChanged(m_project, m_comparison, open && !m_comparison.maps.isEmpty());
}

void HistoryPanel::selectMap(const MapInfo &map)
{
    m_comparison.current = int(qMax<qsizetype>(0, m_comparison.maps.indexOf(map)));
    for (int i = 0; i < m_changes->topLevelItemCount(); ++i)
        if (const auto *m = mapAt(m_changes->topLevelItem(i)); m && m->map == map) {
            const QSignalBlocker quiet(m_changes);
            m_changes->setCurrentItem(m_changes->topLevelItem(i));
            m_changes->viewport()->update();
            return;
        }
}

// The numbers that can be seen get what they need, the names the rest.
void HistoryPanel::fitColumns()
{
    const QFontMetrics fm(m_changes->font());
    for (int c = 1; c < 4; ++c) {
        int width = fm.horizontalAdvance(m_changes->headerItem()->text(c)) + 6;
        for (int i = 0; i < m_changes->topLevelItemCount(); ++i) {
            const auto *top = m_changes->topLevelItem(i);
            width = qMax(width, fm.horizontalAdvance(top->text(c)));
            for (int k = 0; top->isExpanded() && k < top->childCount(); ++k)
                width = qMax(width, fm.horizontalAdvance(top->child(k)->text(c)));
        }
        m_changes->header()->resizeSection(c, qMin(width + 14, Theme::px(c == 3 ? 120 : 96)));
    }
}

// ── Actions ─────────────────────────────────────────────────────────────────
void HistoryPanel::goBack()
{
    const int i = selected();
    if (!m_project || i < -1) return;
    const QString label = m_project->historyLabel(i);
    m_followNewest = true;
    if (m_project->goBackTo(i)) emit statusMessage(tr("Back to %1. Ctrl+Z takes this back.").arg(label));
    else emit statusMessage(tr("%1 is the same as the current version.").arg(label));
}

void HistoryPanel::restoreSelectedMap()
{
    const auto *map = mapAt(m_changes->currentItem());
    const int i = selected();
    if (!map || !m_project || i < -1) return;
    const auto range = mapchanges::range(map->map, map->part);
    const QString name = map->map.name;            // the refresh drops m_result
    if (m_project->goBackTo(i, range.first, range.second, name))
        emit statusMessage(tr("%1 has its old values again. Ctrl+Z takes this back.").arg(name));
    else
        emit statusMessage(tr("%1 already has these values.").arg(name));
}

void HistoryPanel::rename()
{
    const int i = selected();
    if (!m_project || i < -1) return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Name This Version"),
                                               tr("Name, for example “after the first test drive”:"),
                                               QLineEdit::Normal, m_project->history().name(i), &ok).trimmed();
    if (ok && m_project && i < m_project->history().size()) m_project->nameHistoryVersion(i, name);
}

void HistoryPanel::exportRom()
{
    const int i = selected();
    if (!m_project || i < -1) return;
    QString file = m_project->displayName() + QLatin1Char('_') + m_project->historyLabel(i) + QStringLiteral(".bin");
    file.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|#\\s]+")), QStringLiteral("_"));
    const QByteArray rom = m_project->history().state(i);
    const QString path = QFileDialog::getSaveFileName(this, tr("Export This Version"), file,
                                                      tr("ROM files (*.bin);;All files (*)"));
    if (path.isEmpty()) return;
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(rom) != rom.size() || !out.flush())
        QMessageBox::warning(this, tr("Export This Version"), tr("Cannot write %1:\n%2").arg(path, out.errorString()));
    else
        emit statusMessage(tr("Exported: %1").arg(path));
}

void HistoryPanel::fillMenu(QMenu *menu)
{
    const int i = selected();
    if (!m_project || i < -1) return;
    const bool old = i < m_project->history().size() - 1;
    menu->addAction(Icons::get(QStringLiteral("history")), tr("Go Back to This Version"), this, &HistoryPanel::goBack)
        ->setEnabled(old);
    menu->addAction(Icons::get(QStringLiteral("tag")), tr("Name…"), this, &HistoryPanel::rename);
    menu->addSeparator();
    menu->addAction(Icons::get(QStringLiteral("copy")), tr("Open This Version as a Copy"), this, [this, i] {
        emit openRequested(m_project, m_project->history().state(i), m_project->historyLabel(i));
    });
    menu->addAction(Icons::get(QStringLiteral("download")), tr("Export This Version…"), this, &HistoryPanel::exportRom);
}
