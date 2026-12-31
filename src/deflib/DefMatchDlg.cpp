/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "DefMatchDlg.h"
#include "theme.h"
#include "edit/MapGrid.h"

#include <QAbstractTableModel>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QTableView>
#include <QVBoxLayout>
#include <algorithm>

namespace {
enum Column { ColMap, ColDescription, ColAddress, ColSize, ColUnit, ColMatch, ColSource, ColNote, ColCount };
enum Show { ShowAll, ShowCertain, ShowUncertain };
} // namespace

class DefMatchModel : public QAbstractTableModel {
public:
    explicit DefMatchModel(const QVector<DefLibrary::Match> &maps, QObject *parent)
        : QAbstractTableModel(parent), m_maps(maps), m_ticked(maps.size())
    {
        for (int i = 0; i < maps.size(); ++i) m_ticked[i] = certain(i) || maps[i].inPlace;
    }
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_maps.size()); }
    int columnCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : ColCount; }
    const DefLibrary::Match &at(int row) const { return m_maps[row]; }
    bool certain(int row) const { return m_maps[row].score >= DefLibrary::kSafeScore; }
    bool ticked(int row) const  { return m_ticked[row]; }

    QVariant headerData(int section, Qt::Orientation o, int role) const override
    {
        if (o != Qt::Horizontal || role != Qt::DisplayRole) return {};
        switch (section) {
        case ColMap:         return DefMatchDlg::tr("Map");
        case ColDescription: return DefMatchDlg::tr("Description");
        case ColAddress:     return DefMatchDlg::tr("Address");
        case ColSize:        return DefMatchDlg::tr("Size");
        case ColUnit:        return DefMatchDlg::tr("Unit");
        case ColMatch:       return DefMatchDlg::tr("Certainty");
        case ColSource:      return DefMatchDlg::tr("Source");
        case ColNote:        return DefMatchDlg::tr("Note");
        }
        return {};
    }
    QVariant data(const QModelIndex &i, int role) const override
    {
        const DefLibrary::Match &r = m_maps[i.row()];
        const MapInfo &m = r.map;
        if (role == Qt::CheckStateRole && i.column() == ColMap)
            return m_ticked[i.row()] ? Qt::Checked : Qt::Unchecked;
        if (role == Qt::ToolTipRole && (i.column() <= ColDescription || i.column() == ColNote))
            return data(i, Qt::DisplayRole);
        if (role == Qt::ForegroundRole && i.column() == ColMatch && !certain(i.row()))
            return Theme::tone(Theme::Tone::Attention);
        const bool sort = role == Qt::UserRole;
        if (role != Qt::DisplayRole && !sort) return {};
        const int columns = mapgrid::columns(m), rows = mapgrid::rows(m);
        switch (i.column()) {
        case ColMap:         return m.name;
        case ColDescription: return m.description;
        case ColAddress:
            if (sort) return m.cellDataStart();
            return QStringLiteral("0x%1").arg(m.cellDataStart(), 6, 16, QLatin1Char('0'));
        case ColSize:
            if (sort) return columns * rows;
            return QStringLiteral("%1 × %2").arg(columns).arg(rows);
        case ColUnit:        return m.scaling.unit;
        case ColMatch:       return sort ? QVariant(r.score) : QVariant(QStringLiteral("%1 %").arg(r.score));
        case ColSource:      return r.from;
        case ColNote:        return r.notes.join(QStringLiteral("; "));
        }
        return {};
    }
    Qt::ItemFlags flags(const QModelIndex &i) const override
    {
        const Qt::ItemFlags f = QAbstractTableModel::flags(i);
        return i.column() == ColMap ? f | Qt::ItemIsUserCheckable : f;
    }
    bool setData(const QModelIndex &i, const QVariant &v, int role) override
    {
        if (role != Qt::CheckStateRole || i.column() != ColMap) return false;
        m_ticked[i.row()] = v.toInt() == Qt::Checked;
        emit dataChanged(i, i, {role});
        return true;
    }
    void tick(const QVector<int> &rows, bool on)
    {
        for (int r : rows) m_ticked[r] = on;
        if (!m_maps.isEmpty())
            emit dataChanged(index(0, ColMap), index(rowCount() - 1, ColMap), {Qt::CheckStateRole});
    }

private:
    QVector<DefLibrary::Match> m_maps;
    QVector<bool>              m_ticked;
};

namespace {
class Filter : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void set(const QString &text, int show)
    {
        m_text = text;
        m_show = show;
        invalidate();
    }

protected:
    bool filterAcceptsRow(int row, const QModelIndex &) const override
    {
        const auto *model = static_cast<const DefMatchModel *>(sourceModel());
        if (m_show != ShowAll && model->certain(row) != (m_show == ShowCertain)) return false;
        const MapInfo &m = model->at(row).map;
        return m_text.isEmpty() || m.name.contains(m_text, Qt::CaseInsensitive)
            || m.description.contains(m_text, Qt::CaseInsensitive);
    }

private:
    QString m_text;
    int     m_show = ShowAll;
};
} // namespace

DefMatchDlg::DefMatchDlg(const QString &romName, const DefLibrary::MatchResult &result, int known,
                         QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Known maps in %1").arg(romName));
    resize(1080, 640);
    auto *root = new QVBoxLayout(this);

    const int count = int(result.maps.size()), sure = result.certain();
    QString text = tr("The definition library knows %n map(s) of this ROM.", nullptr, count);
    const bool places = std::all_of(result.maps.cbegin(), result.maps.cend(), [](const DefLibrary::Match &m) { return m.inPlace; });
    text += QLatin1Char(' ')
          + (!places        ? tr("%1 are certain and ticked, %2 need a look.").arg(sure).arg(count - sure)
             : count > sure ? tr("It is the same software version, so all are ticked. The names of %n are not certain.", nullptr, count - sure)
                            : tr("It is the same software version, so all are ticked."));
    if (known > 0) text += QLatin1Char(' ') + tr("%n more are already in the project.", nullptr, known);
    QStringList from = result.from.first(qMin<qsizetype>(3, result.from.size()));
    if (result.from.size() > from.size()) from << QStringLiteral("…");
    text += QLatin1Char('\n') + tr("Definitions from: %1").arg(from.join(QStringLiteral(", ")));
    auto *summary = new QLabel(text);
    summary->setTextFormat(Qt::PlainText);
    summary->setWordWrap(true);
    root->addWidget(summary);

    auto *bar = new QHBoxLayout();
    m_search = new QLineEdit();
    m_search->setPlaceholderText(tr("Search name or description…"));
    m_search->setClearButtonEnabled(true);
    bar->addWidget(m_search, 1);
    m_show = new QComboBox();
    m_show->addItem(tr("All maps"), ShowAll);
    m_show->addItem(tr("Only certain ones"), ShowCertain);
    m_show->addItem(tr("Only uncertain ones"), ShowUncertain);
    bar->addWidget(m_show);
    auto *tick = new QPushButton(tr("Tick all shown"));
    auto *untick = new QPushButton(tr("Untick all shown"));
    for (auto *b : {tick, untick}) { b->setAutoDefault(false); bar->addWidget(b); }
    root->addLayout(bar);

    m_model = new DefMatchModel(result.maps, this);
    m_proxy = new Filter(this);
    m_proxy->setSourceModel(m_model);
    m_proxy->setSortRole(Qt::UserRole);
    m_proxy->setSortCaseSensitivity(Qt::CaseInsensitive);
    m_table = new QTableView();
    m_table->setModel(m_proxy);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(ColAddress, Qt::AscendingOrder);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setWordWrap(false);
    m_table->verticalHeader()->hide();
    const int widths[ColCount] = {210, 230, 80, 75, 70, 75, 150, 100};
    for (int c = 0; c < ColCount; ++c) m_table->setColumnWidth(c, widths[c]);
    m_table->horizontalHeader()->setStretchLastSection(true);
    root->addWidget(m_table, 1);

    auto *buttons = new QDialogButtonBox();
    m_apply = buttons->addButton(QString(), QDialogButtonBox::AcceptRole);
    m_apply->setDefault(true);
    buttons->addButton(tr("Do not use"), QDialogButtonBox::RejectRole);
    root->addWidget(buttons);

    const auto filter = [this] {
        static_cast<Filter *>(m_proxy)->set(m_search->text().trimmed(), m_show->currentData().toInt());
    };
    connect(m_search, &QLineEdit::textChanged, this, filter);
    connect(m_show, &QComboBox::currentIndexChanged, this, filter);
    const auto tickShown = [this](bool on) {
        QVector<int> rows;
        for (int i = 0; i < m_proxy->rowCount(); ++i)
            rows.append(m_proxy->mapToSource(m_proxy->index(i, 0)).row());
        m_model->tick(rows, on);
    };
    connect(tick, &QPushButton::clicked, this, [tickShown] { tickShown(true); });
    connect(untick, &QPushButton::clicked, this, [tickShown] { tickShown(false); });
    connect(m_model, &QAbstractItemModel::dataChanged, this, &DefMatchDlg::updateSummary);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    updateSummary();
}

void DefMatchDlg::updateSummary()
{
    const int n = int(chosen().size());
    m_apply->setText(tr("Use %n map(s)", nullptr, n));
    m_apply->setEnabled(n > 0);
}

QVector<DefLibrary::Match> DefMatchDlg::chosen() const
{
    QVector<DefLibrary::Match> out;
    for (int i = 0; i < m_model->rowCount(); ++i)
        if (m_model->ticked(i)) out.append(m_model->at(i));
    return out;
}
