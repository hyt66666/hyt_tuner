/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "disasmdlg.h"
#include "theme.h"
#include "icons.h"
#include "uiwidgets.h"
#include "ecu/SiemensNames.h"
#include "ecu/Simk4x.h"
#include "edit/MapGrid.h"

#include <QAbstractTableModel>
#include <QClipboard>
#include <QCompleter>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QRegularExpression>
#include <QShortcut>
#include <QSplitter>
#include <QStringListModel>
#include <QTableView>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtEndian>

using Role = Simk4xMaps::Role;
using How = Simk4xProgram::How;
using Flow = C167::Flow;

namespace {
enum Column { ColAddress, ColBytes, ColCode, ColRemark, ColCount };
constexpr int kMaxLinks = 300;                               // rows below one heading
} // namespace

class DisasmModel : public QAbstractTableModel {
public:
    explicit DisasmModel(const DisasmDlg *dlg, QObject *parent) : QAbstractTableModel(parent), m_dlg(dlg) {}
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_dlg->m_program.rows().size()); }
    int columnCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : ColCount; }
    QVariant headerData(int section, Qt::Orientation o, int role) const override
    {
        if (o != Qt::Horizontal || role != Qt::DisplayRole) return {};
        switch (section) {
        case ColAddress: return DisasmDlg::tr("Address");
        case ColBytes:   return DisasmDlg::tr("Bytes");
        case ColCode:    return DisasmDlg::tr("Instruction");
        case ColRemark:  return DisasmDlg::tr("Meaning");
        }
        return {};
    }
    QVariant data(const QModelIndex &i, int role) const override
    {
        const Simk4xProgram &p = m_dlg->m_program;
        const auto row = p.rows()[i.row()];
        if (role == Qt::FontRole) {
            QFont f = i.column() == ColRemark ? UI::uiFont(10) : UI::fixedFont(10);
            f.setBold(i.column() == ColAddress && p.isRoutine(row.at));
            return f;
        }
        if (role == Qt::BackgroundRole) return row.sure && p.isRoutine(row.at) ? QVariant(Theme::fill()) : QVariant();
        if (role == Qt::ForegroundRole) {
            if (!row.sure || i.column() == ColBytes) return Theme::faint();
            if (i.column() == ColAddress) return {};
            const C167::Line l = p.line(i.row());
            if (i.column() == ColRemark) return p.lookupAt(l.at) ? QVariant(Theme::tone(Theme::Tone::Good)) : QVariant();
            if (l.flow == Flow::Call) return Theme::tone(Theme::Tone::Accent);
            if (l.flow == Flow::Return) return Theme::tone(Theme::Tone::Bad);
            if (l.flow != Flow::Next) return Theme::tone(Theme::Tone::Attention);
            return {};
        }
        if (role == Qt::ToolTipRole && !row.sure)
            return DisasmDlg::tr("Nothing was found that leads here. It may be data and no program.");
        if (role != Qt::DisplayRole && role != Qt::ToolTipRole) return {};
        switch (i.column()) {
        case ColAddress: return DisasmDlg::place(row.at);
        case ColBytes:   return QString::fromLatin1(m_dlg->m_rom.mid(row.at, p.line(i.row()).length).toHex(' ').toUpper());
        case ColCode: {
            const C167::Line l = p.line(i.row());
            if (l.name.isEmpty()) return QStringLiteral("—");
            return l.name.leftJustified(6) + QLatin1Char(' ') + l.operands;
        }
        case ColRemark:  return m_dlg->remark(p.line(i.row()));
        }
        return {};
    }

private:
    const DisasmDlg *m_dlg;
};

bool DisasmDlg::isSupported(const QByteArray &rom) { return Simk4x::identify(rom).ok; }

QString DisasmDlg::place(int address) { return QStringLiteral("%1").arg(QString::number(address, 16).toUpper(), 6, QLatin1Char('0')); }

QString DisasmDlg::title(const MapInfo &m)
{
    const QString use = SiemensNames::purpose(m).title;
    return use.isEmpty() ? m.name : use + QStringLiteral(" (") + m.name + QLatin1Char(')');
}

DisasmDlg::DisasmDlg(const QByteArray &rom, const QVector<MapInfo> &maps, const QString &name, QWidget *parent)
    : QDialog(parent), m_program(rom), m_rom(rom), m_maps(maps)
{
    setWindowTitle(tr("Disassembly: %1").arg(name));
    setWindowFlag(Qt::WindowMaximizeButtonHint);
    resize(Theme::px(1180), Theme::px(720));

    for (int i = 0; i < m_maps.size(); ++i) {
        const int at = int(m_maps[i].cellDataStart());
        if (!m_mapAt.contains(at)) m_mapAt.insert(at, i);
    }
    const Simk4xMaps::Units units(rom, m_program.trace().maps, m_maps);
    for (const auto &lookup : m_program.trace().lookups)
        for (const auto &a : lookup.axes) {
            const Simk4xMaps::Unit u = units.of(a);
            const QString quantity = u.name.isEmpty() ? u.scaling.unit : u.name;
            if (quantity.isEmpty()) continue;
            m_axes.insert(a.address, quantity);
            if (a.input && !m_variables.contains(a.input)) m_variables.insert(a.input, quantity);
        }

    auto *root = new QVBoxLayout(this);
    auto *bar = new QHBoxLayout();
    const auto button = [&](const char *icon, const QString &tip) {
        auto *b = new QToolButton();
        b->setIcon(Icons::get(QString::fromLatin1(icon)));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setEnabled(false);
        bar->addWidget(b);
        return b;
    };
    m_backButton = button("chevron-left", tr("Back to where you came from"));
    m_forwardButton = button("chevron-right", tr("Forward"));
    m_search = new QLineEdit();
    m_search->setClearButtonEnabled(true);
    m_search->setPlaceholderText(tr("Address (22F26 or 0A:2F26) or name of a map, then Enter"));
    QStringList names;
    for (const MapInfo &m : std::as_const(m_maps)) names << title(m);
    names.removeDuplicates();
    names.sort(Qt::CaseInsensitive);
    auto *completer = new QCompleter(names, this);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains);
    completer->setMaxVisibleItems(14);
    m_search->setCompleter(completer);
    bar->addWidget(m_search, 1);
    root->addLayout(bar);

    auto *split = new QSplitter(Qt::Horizontal);
    m_model = new DisasmModel(this, this);
    m_table = new QTableView();
    m_table->setModel(m_model);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ContiguousSelection);
    m_table->setShowGrid(false);
    m_table->setWordWrap(false);
    m_table->setTabKeyNavigation(false);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    m_table->verticalHeader()->hide();
    const QFontMetrics mono(UI::fixedFont(10));
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_table->verticalHeader()->setDefaultSectionSize(mono.height() + 7);
    m_table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_table->horizontalHeader()->setHighlightSections(false);
    const int characters[] = {9, 14, 32};
    for (int c = 0; c < ColRemark; ++c) m_table->setColumnWidth(c, mono.horizontalAdvance(QString(characters[c], QLatin1Char('0'))));
    m_table->horizontalHeader()->setStretchLastSection(true);
    split->addWidget(m_table);
    m_links = new QTreeWidget();
    m_links->setHeaderHidden(true);
    m_links->setColumnCount(1);
    m_links->setIndentation(14);
    m_links->setTextElideMode(Qt::ElideRight);
    split->addWidget(m_links);
    split->setStretchFactor(0, 1);
    split->setSizes({Theme::px(850), Theme::px(310)});
    split->setChildrenCollapsible(false);
    root->addWidget(split, 1);

    m_text = new QLabel();
    m_text->setTextFormat(Qt::PlainText);
    m_text->setWordWrap(true);
    m_text->setMinimumHeight(2 * fontMetrics().lineSpacing() + 6);
    m_text->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_text->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(m_text);
    m_status = new QLabel(tr("Double click follows a call or jump, also in the list on the right. Grey lines may be data. Only for reading: nothing here changes the ROM."));
    m_status->setWordWrap(true);
    m_status->setStyleSheet(Theme::css("color:" + Theme::faint().name() + ";"));
    root->addWidget(m_status);

    connect(m_backButton, &QToolButton::clicked, this, [this] { step(m_back, m_forward); });
    connect(m_forwardButton, &QToolButton::clicked, this, [this] { step(m_forward, m_back); });
    connect(new QShortcut(QKeySequence::Back, this), &QShortcut::activated, m_backButton, &QToolButton::click);
    connect(new QShortcut(QKeySequence::Forward, this), &QShortcut::activated, m_forwardButton, &QToolButton::click);
    connect(new QShortcut(QKeySequence::Copy, m_table, nullptr, nullptr, Qt::WidgetShortcut), &QShortcut::activated, this, &DisasmDlg::copyRows);
    connect(m_search, &QLineEdit::returnPressed, this, [this] { find(m_search->text()); });
    connect(completer, qOverload<const QString &>(&QCompleter::activated), this, &DisasmDlg::find, Qt::QueuedConnection);
    connect(m_table, &QTableView::doubleClicked, this, &DisasmDlg::follow);
    connect(m_table, &QTableView::customContextMenuRequested, this, &DisasmDlg::showMenu);
    connect(m_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this, &DisasmDlg::selected);
    const auto open = [this](QTreeWidgetItem *item) {
        const QVariant at = item->data(0, Qt::UserRole);
        if (at.isValid()) go(m_program.rowAt(at.toInt()));
    };
    // Later: going there fills this list anew.
    connect(m_links, &QTreeWidget::itemActivated, this, open, Qt::QueuedConnection);

    // Start where something is to be seen: the first lookup of a map.
    for (const auto &l : m_program.trace().lookups)
        if (l.role == Role::Map && !l.addresses.isEmpty()) { showAddress(l.call); break; }
    if (currentRow() < 0 && m_model->rowCount()) showAddress(m_program.rows().first().at);
    m_back.clear();
    m_backButton->setEnabled(false);
    m_table->setFocus();
}

DisasmDlg::~DisasmDlg() = default;

// ── Names ────────────────────────────────────────────────────────────────────

const MapInfo *DisasmDlg::mapAt(int address) const
{
    auto i = m_mapAt.upperBound(address);
    if (i == m_mapAt.cbegin()) return nullptr;
    --i;
    const MapInfo &m = m_maps[*i];
    return address < i.key() + qMax(1, m.cellDataLength()) ? &m : nullptr;
}

QString DisasmDlg::dataName(int address) const
{
    if (const MapInfo *m = mapAt(address)) {
        const int inside = address - int(m->cellDataStart());
        return inside ? tr("%1, byte %2").arg(title(*m)).arg(inside) : title(*m);
    }
    if (const QString axis = m_axes.value(address); !axis.isEmpty()) return tr("axis %1").arg(axis);
    return {};
}

QString DisasmDlg::variableName(int address) const { return m_variables.value(address); }

QString DisasmDlg::remark(const C167::Line &l, bool withRoutine) const
{
    const auto nameOr = [&](int at, const QString &what) {
        const QString n = dataName(at);
        return n.isEmpty() ? QStringLiteral("%1 %2").arg(what, place(at)) : n;
    };
    QString s;
    if (const auto *lookup = m_program.lookupAt(l.at)) {
        const bool axis = lookup->role == Role::Rows || lookup->role == Role::Columns;
        QStringList what;
        for (int i = 0; i < qMin<qsizetype>(3, lookup->addresses.size()); ++i)
            what << nameOr(lookup->addresses[i], axis ? tr("axis") : tr("map"));
        if (lookup->addresses.size() > what.size()) what << QStringLiteral("…");
        const QString all = what.join(tr(" or "));
        if (all.isEmpty())                      s = axis ? tr("Finds the position on an axis") : tr("Reads a map; which one is calculated");
        else if (lookup->role == Role::Rows)    s = tr("Finds the row: %1").arg(all);
        else if (lookup->role == Role::Columns) s = tr("Finds the column: %1").arg(all);
        else if (lookup->role == Role::Curve)   s = tr("Reads the curve: %1").arg(all);
        else                                    s = tr("Reads the map: %1").arg(all);
    } else if (const int at = m_program.data(l); at >= 0) {
        const QString n = dataName(at);
        if (l.memory >= 0) {
            const int v = l.memoryBytes == 1 || at + 2 > m_rom.size() ? quint8(m_rom[at]) : qFromLittleEndian<quint16>(m_rom.constData() + at);
            s = tr("%1 = %2 (raw)").arg(n.isEmpty() ? tr("value at %1").arg(place(at)) : n).arg(v);
        } else if (!n.isEmpty()) {
            s = l.index >= 0 ? tr("from the table: %1").arg(n) : tr("address of: %1").arg(n);
        }
    } else if (const int v = m_program.variable(l); v >= 0) {
        s = variableName(v);
    } else if (l.flow == Flow::Call && l.target >= 0) {
        int maps = 0;
        const int end = m_program.routineEnd(l.target);
        for (const auto &x : m_program.trace().lookups)
            maps += x.call >= l.target && x.call < end && (x.role == Role::Map || x.role == Role::Curve);
        s = m_program.trace().routines.contains(l.target) ? tr("Map lookup")
          : maps ? tr("Subroutine that reads %n map(s)", nullptr, maps) : tr("Subroutine");
    } else if (l.flow == Flow::Branch && l.condition) {
        s = C167::conditionText(l.condition);
    }
    if (withRoutine && m_program.isRoutine(l.at)) {
        const auto known = m_program.trace().routines.constFind(l.at);
        const QString start = known != m_program.trace().routines.cend()
            ? (known->role == Role::Rows || known->role == Role::Columns ? tr("▸ Routine that finds the position on an axis")
                                                                         : tr("▸ Routine that reads a map"))
            : tr("▸ Start of a subroutine");
        s = s.isEmpty() ? start : start + QStringLiteral("  ·  ") + s;
    }
    return s;
}

// ── Moving ───────────────────────────────────────────────────────────────────

int DisasmDlg::currentRow() const { return m_table->currentIndex().isValid() ? m_table->currentIndex().row() : -1; }

void DisasmDlg::go(int row)
{
    if (row < 0) return;
    const int before = currentRow();
    if (before >= 0 && before != row) {
        m_back.append(before);
        m_forward.clear();
    }
    if (before == row) selected();                           // after a search that found nothing
    m_table->setCurrentIndex(m_model->index(row, 0));
    m_table->scrollTo(m_model->index(row, 0), QAbstractItemView::PositionAtCenter);
    m_backButton->setEnabled(!m_back.isEmpty());
    m_forwardButton->setEnabled(!m_forward.isEmpty());
}

void DisasmDlg::step(QVector<int> &from, QVector<int> &to)
{
    if (from.isEmpty()) return;
    const int row = from.takeLast();
    if (currentRow() >= 0) to.append(currentRow());
    m_table->setCurrentIndex(m_model->index(row, 0));
    m_table->scrollTo(m_model->index(row, 0), QAbstractItemView::PositionAtCenter);
    m_backButton->setEnabled(!m_back.isEmpty());
    m_forwardButton->setEnabled(!m_forward.isEmpty());
}

void DisasmDlg::showAddress(int address)
{
    const int row = m_program.rowAt(address);
    if (row >= 0) go(row);
}

void DisasmDlg::showReaders(const MapInfo &map)
{
    const int at = int(map.cellDataStart());
    const auto uses = m_program.usesOf(at, map.cellDataLength());
    if (uses.isEmpty()) m_links->clear();
    else go(m_program.rowAt(uses.first().at));
    showUses(at, map.cellDataLength(), title(map));
    m_text->setText(uses.isEmpty()
        ? tr("No instruction was found that reads “%1”. The program may calculate its address, or it is not used in this version.").arg(title(map))
        : tr("%n place(s) in the program use “%1”. The first one is selected, all are listed on the right.", nullptr, int(uses.size())).arg(title(map)));
}

void DisasmDlg::find(const QString &typed)
{
    const QString text = typed.trimmed();
    if (text.isEmpty()) return;
    for (const MapInfo &m : std::as_const(m_maps))
        if (title(m) == text || m.name.compare(text, Qt::CaseInsensitive) == 0) { showReaders(m); return; }
    static const QRegularExpression address(QStringLiteral("^(?:0x)?(?:([0-9a-f]{1,2}):)?([0-9a-f]{1,6})h?$"), QRegularExpression::CaseInsensitiveOption);
    if (const auto m = address.match(text); m.hasMatch()) {
        const bool segment = !m.captured(1).isEmpty();
        int at = m.captured(2).toInt(nullptr, 16);
        if (segment) at = (m.captured(1).toInt(nullptr, 16) << 16 | (at & 0xFFFF)) & int(m_rom.size() - 1);
        if (at < m_rom.size()) {
            // In the calibration there is no program, but something that reads it.
            const int row = m_program.rowAt(at);
            if (row >= 0 && m_program.rows()[row].at <= at) { go(row); return; }
            at = m_program.firstValue(at);
            if (const MapInfo *map = mapAt(at)) { showReaders(*map); return; }
            const auto uses = m_program.usesOf(at, 1);
            if (uses.isEmpty()) m_links->clear();
            else go(m_program.rowAt(uses.first().at));
            showUses(at, 1, place(at));
            m_text->setText(uses.isEmpty() ? tr("There is no program at %1, and nothing was found that reads it.").arg(place(at))
                                           : tr("%1 is data. The selected instruction reads it.").arg(place(at)));
            return;
        }
    }
    for (const MapInfo &m : std::as_const(m_maps))
        if (title(m).contains(text, Qt::CaseInsensitive)) { showReaders(m); return; }
    m_text->setText(tr("“%1” is neither an address in this ROM nor the name of a map.").arg(text));
}

void DisasmDlg::follow()
{
    const int row = currentRow();
    if (row < 0) return;
    const C167::Line l = m_program.line(row);
    if (l.target >= 0) { showAddress(l.target); return; }
    int at = m_program.data(l);
    if (const auto *lookup = m_program.lookupAt(l.at); lookup && !lookup->addresses.isEmpty()) at = lookup->addresses.first();
    if (const MapInfo *m = at < 0 ? nullptr : mapAt(at)) emit mapRequested(*m);
}

// ── What belongs together ────────────────────────────────────────────────────

namespace {
QTreeWidgetItem *heading(QTreeWidget *tree, const QString &text)
{
    auto *h = new QTreeWidgetItem(tree, {text});
    h->setToolTip(0, text);
    h->setFont(0, UI::uiFont(10, QFont::DemiBold));
    h->setFlags(Qt::ItemIsEnabled);
    h->setExpanded(true);
    return h;
}
QTreeWidgetItem *entry(QTreeWidgetItem *parent, const QString &text)
{
    auto *e = new QTreeWidgetItem(parent, {text});
    e->setToolTip(0, text);
    return e;
}
} // namespace

void DisasmDlg::showUses(int address, int length, const QString &name)
{
    for (int i = 0; i < m_links->topLevelItemCount(); ++i)
        if (m_links->topLevelItem(i)->data(0, Qt::UserRole + 2) == QVariant(address)) return;    // there already
    const auto uses = m_program.usesOf(address, length);
    auto *h = heading(m_links, tr("Used by the program: %1").arg(name));
    h->setData(0, Qt::UserRole + 2, address);
    m_links->insertTopLevelItem(0, m_links->takeTopLevelItem(m_links->indexOfTopLevelItem(h)));
    h->setExpanded(true);
    for (const auto &u : uses.first(qMin<qsizetype>(kMaxLinks, uses.size()))) {
        const QString how = u.how == How::Lookup ? tr("looks it up") : u.how == How::Read ? tr("reads it directly")
                          : u.how == How::Table ? tr("reads from it as a table") : tr("loads this number, maybe its address");
        const int routine = m_program.routineOf(u.at);
        auto *e = entry(h, place(u.at) + QStringLiteral("  ") + how + (routine < 0 ? QString() : QStringLiteral("  ·  ") + tr("in %1").arg(place(routine))));
        e->setData(0, Qt::UserRole, u.at);
    }
    if (uses.isEmpty()) entry(h, tr("nothing found"))->setFlags(Qt::NoItemFlags);
}

void DisasmDlg::selected()
{
    const int row = currentRow();
    if (row < 0) return;
    const C167::Line l = m_program.line(row);
    const bool sure = m_program.rows()[row].sure;
    QString text = l.text() + QStringLiteral("  —  ") + C167::explain(l);
    if (const QString r = remark(l, false); !r.isEmpty() && !(l.flow == Flow::Branch)) text += QLatin1Char('\n') + r;
    if (!sure) text += QLatin1Char('\n') + tr("Nothing was found that leads here. It may be data and no program.");
    m_text->setText(text);

    m_links->clear();
    // The map or axis this instruction is about.
    QVector<int> about;
    if (const auto *lookup = m_program.lookupAt(l.at)) about = lookup->addresses.first(qMin<qsizetype>(4, lookup->addresses.size()));
    else if (const int at = m_program.data(l); at >= 0 && (l.memory >= 0 || !dataName(at).isEmpty())) about = {at};
    for (auto i = about.crbegin(); i != about.crend(); ++i) {
        const MapInfo *m = mapAt(*i);
        const QString n = dataName(*i);
        if (m) showUses(int(m->cellDataStart()), m->cellDataLength(), title(*m));
        else showUses(*i, 1, n.isEmpty() ? place(*i) : n);
    }
    const int routine = m_program.routineOf(l.at);
    if (routine < 0 || !sure) return;
    const auto callers = m_program.callers(routine);
    auto *h = heading(m_links, tr("Subroutine %1 is called %n time(s)", nullptr, int(callers.size())).arg(place(routine)));
    for (const int at : callers.first(qMin<qsizetype>(kMaxLinks, callers.size()))) {
        const int from = m_program.routineOf(at);
        entry(h, place(at) + (from < 0 ? QString() : QStringLiteral("  ·  ") + tr("in %1").arg(place(from))))->setData(0, Qt::UserRole, at);
    }
    h->setExpanded(callers.size() <= 12);
    // Everything the routine reads.
    const int end = m_program.routineEnd(routine);
    QTreeWidgetItem *maps = nullptr;
    QVector<int> seen;
    for (const auto &x : m_program.trace().lookups) {
        if (x.call < routine || x.call >= end || (x.role != Role::Map && x.role != Role::Curve)) continue;
        for (const int at : x.addresses) {
            if (seen.contains(at)) continue;
            seen.append(at);
            if (!maps) maps = heading(m_links, QString());
            const QString n = dataName(at);
            entry(maps, n.isEmpty() ? tr("map") + QLatin1Char(' ') + place(at) : n)->setData(0, Qt::UserRole, x.call);
        }
    }
    if (maps) maps->setText(0, tr("Maps it reads (%1)").arg(seen.size()));
    const auto jumps = m_program.jumpsTo(l.at);
    if (!jumps.isEmpty()) {
        auto *j = heading(m_links, tr("Jumps to this line"));
        for (const int at : jumps.first(qMin<qsizetype>(kMaxLinks, jumps.size()))) entry(j, place(at))->setData(0, Qt::UserRole, at);
    }
}

void DisasmDlg::copyRows()
{
    QStringList out;
    auto rows = m_table->selectionModel()->selectedRows();
    std::sort(rows.begin(), rows.end());
    for (const QModelIndex &i : std::as_const(rows)) {
        const C167::Line l = m_program.line(i.row());
        const QString r = remark(l);
        QString s = place(l.at) + QStringLiteral("  ") + (l.name.isEmpty() ? QStringLiteral("—") : l.name.leftJustified(6) + QLatin1Char(' ') + l.operands);
        if (!r.isEmpty()) s = s.leftJustified(42) + QStringLiteral(" ; ") + r;
        out << s.trimmed();
    }
    QGuiApplication::clipboard()->setText(out.join(QLatin1Char('\n')));
}

void DisasmDlg::showMenu(const QPoint &pos)
{
    const int row = currentRow();
    if (row < 0) return;
    const C167::Line l = m_program.line(row);
    int at = m_program.data(l);
    if (const auto *lookup = m_program.lookupAt(l.at); lookup && !lookup->addresses.isEmpty()) at = lookup->addresses.first();
    const MapInfo *map = at < 0 ? nullptr : mapAt(at);
    QMenu menu(this);
    if (l.target >= 0) menu.addAction(tr("Go to %1").arg(place(l.target)), this, [this, l] { showAddress(l.target); });
    if (map) menu.addAction(tr("Open map: %1").arg(title(*map)), this, [this, m = *map] { emit mapRequested(m); });
    if (at >= 0) menu.addAction(tr("Show the data in the hexdump"), this, [this, at] { emit hexRequested(uint32_t(at)); });
    menu.addAction(tr("Show this place in the hexdump"), this, [this, l] { emit hexRequested(uint32_t(l.at)); });
    menu.addSeparator();
    menu.addAction(tr("Copy"), this, &DisasmDlg::copyRows);
    menu.exec(m_table->viewport()->mapToGlobal(pos));
}
