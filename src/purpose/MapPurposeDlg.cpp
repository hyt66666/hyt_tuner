/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "MapPurposeDlg.h"
#include "edit/MapGrid.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>

namespace {

// Shows 0.0234375 instead of 0.023437500000.
class NumberBox : public QDoubleSpinBox {
public:
    explicit NumberBox(double value)
    {
        setDecimals(12);
        setRange(-1e6, 1e6);
        setButtonSymbols(QAbstractSpinBox::NoButtons);
        setValue(value);
    }
    QString textFromValue(double v) const override { return locale().toString(v, 'g', 10); }
    QSize sizeHint() const override { return {120, QDoubleSpinBox::sizeHint().height()}; }
};

constexpr int kOwnName = -1;

} // namespace

MapPurposeDlg::MapPurposeDlg(const QByteArray &rom, const MapInfo &map, ByteOrder order,
                             const MapPurpose::Guess &guess, const QStringList &usedNames, QWidget *parent)
    : QDialog(parent), m_rom(rom), m_map(map), m_order(order), m_guess(guess), m_used(usedNames)
{
    // Units that are known already need no guess.
    const auto keep = [](MapPurpose::Scale &scale, const AxisInfo &axis) {
        if (scale.isKnown() || !axis.hasScaling || axis.scaling.type == CompuMethod::Type::RationalFunction) return;
        const bool linear = axis.scaling.type == CompuMethod::Type::Linear;
        scale = {axis.inputName.isEmpty() ? axis.scaling.unit : axis.inputName, axis.scaling.unit,
                 linear ? axis.scaling.linA : 1, linear ? axis.scaling.linB : 0};
    };
    keep(m_guess.x, map.xAxis);
    keep(m_guess.y, map.yAxis);
    setWindowTitle(tr("What is %1 for?").arg(map.name));
    resize(720, 0);
    auto *root = new QVBoxLayout(this);

    QString text = guess.reasons.isEmpty()
        ? tr("The numbers give no clue. If you know the map, enter its name and scaling.")
        : tr("Guessed from the numbers, please check:") + QStringLiteral("\n•  ")
              + guess.reasons.join(QStringLiteral("\n•  "));
    auto *why = new QLabel(text);
    why->setTextFormat(Qt::PlainText);
    why->setWordWrap(true);
    root->addWidget(why);

    auto *form = new QFormLayout();
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    m_purpose = new QComboBox();
    QStringList offered;
    for (int i = 0; i < guess.options.size(); ++i) {
        const auto &o = guess.options[i];
        const QString sure = o.isLikely() ? tr("likely")
                           : o.probability >= MapPurpose::kPossible ? tr("possible") : tr("less likely");
        const bool several = std::count_if(guess.options.cbegin(), guess.options.cend(),
                                           [&](const MapPurpose::Option &other) { return other.name == o.name; }) > 1;
        QString name = o.name;
        if (several && o.x.isKnown())
            name += QStringLiteral(": ") + o.x.name + (o.y.isKnown() ? QStringLiteral(" × ") + o.y.name : QString());
        m_purpose->addItem(QStringLiteral("%1  (%2)").arg(name, sure), i);
        offered << o.name;
    }
    m_purpose->addItem(tr("Something else (enter the name below)"), kOwnName);
    m_purpose->insertSeparator(m_purpose->count());
    for (const QString &n : MapPurpose::names())
        if (!offered.contains(n)) m_purpose->addItem(n, kOwnName - 1);
    form->addRow(tr("Purpose:"), m_purpose);
    m_name = new QLineEdit();
    m_name->setObjectName(QStringLiteral("purposeName"));
    form->addRow(tr("Name:"), m_name);
    root->addLayout(form);

    auto *grid = new QGridLayout();
    int column = 0;
    for (const QString &h : {QString(), tr("Quantity"), tr("Unit"), tr("Factor"), tr("Offset"), tr("Result")})
        grid->addWidget(new QLabel(h), 0, column++);
    int line = 0;
    const auto addRow = [&](Row &r, const QString &title, bool named) {
        ++line;
        grid->addWidget(new QLabel(title), line, 0);
        if (named) {
            r.name = new QLineEdit();
            grid->addWidget(r.name, line, 1);
        }
        r.unit = new QLineEdit();
        r.unit->setMaximumWidth(90);
        r.factor = new NumberBox(1);
        r.offset = new NumberBox(0);
        r.preview = new QLabel();
        grid->addWidget(r.unit, line, 2);
        grid->addWidget(r.factor, line, 3);
        grid->addWidget(r.offset, line, 4);
        grid->addWidget(r.preview, line, 5);
        connect(r.unit, &QLineEdit::textChanged, this, &MapPurposeDlg::updatePreview);
        connect(r.factor, &QDoubleSpinBox::valueChanged, this, &MapPurposeDlg::updatePreview);
        connect(r.offset, &QDoubleSpinBox::valueChanged, this, &MapPurposeDlg::updatePreview);
    };
    addRow(m_cells, tr("Values"), false);
    if (map.dimensions.x > 1) addRow(m_x, tr("X axis"), true);
    if (map.dimensions.y > 1) addRow(m_y, tr("Y axis"), true);
    grid->setColumnStretch(5, 1);
    root->addLayout(grid);

    m_signed = new QCheckBox(tr("Values can be negative"));
    m_signed->setChecked(map.dataSigned || guess.cellsSigned);
    connect(m_signed, &QCheckBox::toggled, this, &MapPurposeDlg::updatePreview);
    root->addWidget(m_signed);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto *ok = buttons->addButton(tr("Confirm"), QDialogButtonBox::AcceptRole);
    ok->setDefault(true);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_name, &QLineEdit::textChanged, this, [this, ok] { ok->setEnabled(!m_name->text().trimmed().isEmpty()); });
    connect(m_purpose, &QComboBox::currentIndexChanged, this, &MapPurposeDlg::choose);
    ok->setEnabled(false);

    // Without a decent guess nothing is suggested.
    m_purpose->setCurrentIndex(guess.isUseful() ? 0 : m_purpose->findData(kOwnName));
    choose(m_purpose->currentIndex());
}

void MapPurposeDlg::setScale(Row &row, const MapPurpose::Scale &scale)
{
    if (!row.unit) return;
    if (row.name) row.name->setText(scale.name);
    row.unit->setText(scale.unit);
    row.factor->setValue(scale.factor);
    row.offset->setValue(scale.offset);
}

void MapPurposeDlg::choose(int index)
{
    const int option = m_purpose->itemData(index).toInt();
    QString name;
    if (option >= 0) {
        const auto &o = m_guess.options[option];
        name = m_guess.like.isEmpty() || option > 0 ? o.name : m_guess.like;
        setScale(m_x, o.x);
        setScale(m_y, o.y);
        setScale(m_cells, o.cells);
    } else {
        if (option < kOwnName) name = m_purpose->itemText(index);
        setScale(m_x, m_guess.x);
        setScale(m_y, m_guess.y);
        setScale(m_cells, {});
    }
    QString unique = name;
    for (int i = 2; !name.isEmpty() && m_used.contains(unique); ++i)
        unique = QStringLiteral("%1 %2").arg(name).arg(i);
    m_name->setText(unique);
    updatePreview();
}

MapInfo MapPurposeDlg::result() const
{
    MapInfo m = m_map;
    m.name = m_name->text().trimmed();
    m.description = tr("Guessed from the numbers, confirmed by the user");
    m.dataSigned = m_signed->isChecked();
    m.linkConfidence = 0;
    const auto read = [](const Row &r, CompuMethod &c, bool &has) {
        if (!r.unit) return;
        MapPurpose::Scale s;
        s.unit = r.unit->text().trimmed();
        s.factor = r.factor->value() == 0 ? 1 : r.factor->value();
        s.offset = r.offset->value();
        has = s.factor != 1 || s.offset != 0 || !s.unit.isEmpty();
        c = has ? s.toCompuMethod() : CompuMethod();
    };
    read(m_cells, m.scaling, m.hasScaling);
    read(m_x, m.xAxis.scaling, m.xAxis.hasScaling);
    read(m_y, m.yAxis.scaling, m.yAxis.hasScaling);
    if (m_x.name) m.xAxis.inputName = m_x.name->text().trimmed();
    if (m_y.name) m.yAxis.inputName = m_y.name->text().trimmed();
    return m;
}

void MapPurposeDlg::updatePreview()
{
    const MapInfo m = result();
    const auto show = [](QLabel *label, const QVector<double> &v, const CompuMethod &c) {
        if (!label || v.isEmpty()) return;
        const auto [lo, hi] = std::minmax_element(v.cbegin(), v.cend());
        label->setText(QStringLiteral("%1 … %2 %3").arg(c.formatValue(*lo), c.formatValue(*hi), c.unit).trimmed());
    };
    show(m_cells.preview, mapgrid::load(m_rom, m, m_order).v, m.scaling);
    show(m_x.preview, mapgrid::axisValues(m_rom, m.xAxis, mapgrid::columns(m), m_order), m.xAxis.scaling);
    show(m_y.preview, mapgrid::axisValues(m_rom, m.yAxis, mapgrid::rows(m), m_order), m.yAxis.scaling);
}
