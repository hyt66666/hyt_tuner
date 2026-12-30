/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ByteSearchDlg.h"
#include "project.h"
#include "uiwidgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

static constexpr int kShown = 5000;

static QString hexAddress(int a) { return QStringLiteral("0x%1").arg(a, 6, 16, QLatin1Char('0')); }

ByteSearchDlg::ByteSearchDlg(Project *project, std::function<int()> cursor, QWidget *parent)
    : QDialog(parent), m_project(project), m_cursor(std::move(cursor))
{
    setWindowTitle(tr("Find Bytes or Text"));
    resize(720, 480);
    auto *root = new QVBoxLayout(this);

    m_text = new QLineEdit();
    m_text->setObjectName(QStringLiteral("patternEdit"));
    m_text->setClearButtonEnabled(true);
    m_kind = new QComboBox();
    m_kind->addItem(tr("Hexadecimal"), int(BytePattern::Kind::Hex));
    m_kind->addItem(tr("Decimal"), int(BytePattern::Kind::Decimal));
    m_kind->addItem(tr("Text"), int(BytePattern::Kind::Text));
    auto *row = new QHBoxLayout();
    row->addWidget(m_text, 1);
    row->addWidget(m_kind);
    root->addLayout(row);

    auto *help = new QLabel();
    help->setWordWrap(true);
    help->setStyleSheet(Theme::css(QStringLiteral("color:%1;").arg(Theme::textMuted())));
    root->addWidget(help);

    m_case = new QCheckBox(tr("Match case"));
    m_original = new QCheckBox(tr("Search the original data"));
    auto *previous = new QPushButton(tr("Previous"));
    auto *next = new QPushButton(tr("Next"));
    auto *all = new QPushButton(tr("Find all"));
    for (auto *b : {previous, next, all}) b->setAutoDefault(false);
    auto *options = new QHBoxLayout();
    options->addWidget(m_original);
    options->addWidget(m_case);
    options->addStretch(1);
    options->addWidget(previous);
    options->addWidget(next);
    options->addWidget(all);
    root->addLayout(options);

    m_table = new QTableWidget(0, 4);
    m_table->setHorizontalHeaderLabels({tr("Address"), tr("Bytes"), tr("As text"), tr("Map")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->verticalHeader()->setVisible(false);
    m_table->setColumnWidth(0, 100);
    m_table->setColumnWidth(1, 280);
    m_table->setColumnWidth(2, 130);
    m_table->horizontalHeader()->setStretchLastSection(true);
    root->addWidget(m_table, 1);

    m_status = new QLabel();
    m_status->setWordWrap(true);
    root->addWidget(m_status);

    const auto describe = [this, help] {
        const auto kind = BytePattern::Kind(m_kind->currentData().toInt());
        m_case->setVisible(kind == BytePattern::Kind::Text);
        m_text->setPlaceholderText(kind == BytePattern::Kind::Hex ? QStringLiteral("ff ?? 1a 11/22")
                                   : kind == BytePattern::Kind::Decimal ? QStringLiteral("128 ? >10<20")
                                                                        : QStringLiteral("CA655"));
        help->setText(kind == BytePattern::Kind::Text
            ? tr("? stands for any character.")
            : tr("?? = any byte, 11/22 = one of these, >10 or <20 or >10<20 = a range."));
    };
    connect(m_kind, &QComboBox::currentIndexChanged, this, describe);
    describe();
    connect(m_text, &QLineEdit::returnPressed, this, &ByteSearchDlg::findAll);
    connect(all, &QPushButton::clicked, this, &ByteSearchDlg::findAll);
    connect(next, &QPushButton::clicked, this, [this] { step(true); });
    connect(previous, &QPushButton::clicked, this, [this] { step(false); });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        if (const auto *item = m_table->item(m_table->currentRow(), 0))
            emit goToRequested(item->data(Qt::UserRole).toUInt());
    });
    if (project) connect(project, &QObject::destroyed, this, &QWidget::close);
    m_text->setFocus();
}

QByteArray ByteSearchDlg::rom() const
{
    if (!m_project) return {};
    return m_original->isChecked() && !m_project->originalData.isEmpty() ? m_project->originalData
                                                                        : m_project->currentData;
}

bool ByteSearchDlg::parse(BytePattern &pattern)
{
    if (pattern.parse(m_text->text(), BytePattern::Kind(m_kind->currentData().toInt()), m_case->isChecked()))
        return true;
    m_table->setRowCount(0);
    m_status->setText(pattern.errorString());
    return false;
}

void ByteSearchDlg::step(bool forward)
{
    BytePattern pattern;
    if (!parse(pattern)) return;
    const QByteArray data = rom();
    const int from = m_cursor ? m_cursor() : -1;
    int at = forward ? pattern.next(data, from) : pattern.previous(data, from < 0 ? int(data.size()) : from);
    const bool wrapped = at < 0;
    if (wrapped) at = forward ? pattern.next(data, -1) : pattern.previous(data, int(data.size()));
    if (at < 0) {
        m_status->setText(tr("Not found"));
        return;
    }
    emit goToRequested(uint32_t(at));
    m_status->setText(wrapped ? tr("Found at %1, started over").arg(hexAddress(at))
                              : tr("Found at %1").arg(hexAddress(at)));
}

void ByteSearchDlg::findAll()
{
    BytePattern pattern;
    if (!parse(pattern)) return;
    const QByteArray data = rom();
    int total = 0;
    const QVector<int> found = pattern.findAll(data, kShown, &total);
    QVector<MapInfo> maps;
    if (m_project) maps = m_project->maps + m_project->autoDetectedMaps;

    const QSignalBlocker quiet(m_table);
    m_table->setUpdatesEnabled(false);
    m_table->clearSelection();
    m_table->setRowCount(int(found.size()));
    for (int r = 0; r < found.size(); ++r) {
        const int at = found[r];
        const QByteArray bytes = data.mid(at, qBound(8, pattern.size(), 16));
        QString text;
        for (const char c : bytes) text += c >= 32 && c < 127 ? QLatin1Char(c) : QLatin1Char('.');
        QString inside;
        for (const MapInfo &m : std::as_const(maps)) {
            const int start = int(m.cellDataStart());
            if (at >= start && at < start + m.cellDataLength()) { inside = m.name; break; }
        }
        const QString columns[] = {hexAddress(at), QString::fromLatin1(bytes.toHex(' ')), text, inside};
        for (int c = 0; c < 4; ++c) m_table->setItem(r, c, new QTableWidgetItem(columns[c]));
        m_table->item(r, 0)->setData(Qt::UserRole, at);
    }
    m_table->setUpdatesEnabled(true);
    m_status->setText(total == 0 ? tr("Not found")
                      : total > kShown ? tr("%1 places, the first %2 are listed").arg(total).arg(kShown)
                                       : tr("%1 places").arg(total));
}
