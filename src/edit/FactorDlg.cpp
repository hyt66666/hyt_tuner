/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "FactorDlg.h"
#include "uiwidgets.h"

#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

FactorDlg::FactorDlg(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Calculate Factor and Offset"));
    setMinimumWidth(460);
    auto *root = new QVBoxLayout(this);

    auto *samples = new QRadioButton(tr("From two known values"));
    samples->setChecked(true);
    root->addWidget(samples);
    auto *grid = new QGridLayout();
    grid->setContentsMargins(24, 0, 0, 8);
    const auto box = [this](double value) {
        auto *b = new QDoubleSpinBox(this);
        b->setRange(-1e9, 1e9);
        b->setDecimals(6);
        b->setValue(value);
        return b;
    };
    QDoubleSpinBox *in[] = {box(0), box(0), box(100), box(100)};
    grid->addWidget(new QLabel(tr("Raw number")), 0, 0);
    grid->addWidget(new QLabel(tr("Real value")), 0, 2);
    for (int r = 0; r < 2; ++r) {
        grid->addWidget(in[r * 2], r + 1, 0);
        grid->addWidget(new QLabel(QStringLiteral("=")), r + 1, 1);
        grid->addWidget(in[r * 2 + 1], r + 1, 2);
    }
    root->addLayout(grid);

    auto *byFormula = new QRadioButton(tr("From a formula, x is the raw number"));
    root->addWidget(byFormula);
    auto *formula = new QLineEdit(QStringLiteral("(x - 128) * 0.75"));
    auto *indent = new QVBoxLayout();
    indent->setContentsMargins(24, 0, 0, 8);
    indent->addWidget(formula);
    root->addLayout(indent);

    auto *answer = new QLabel();
    answer->setWordWrap(true);
    root->addWidget(answer);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto *ok = buttons->addButton(tr("Use"), QDialogButtonBox::AcceptRole);
    ok->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    const auto refresh = [=] {
        for (auto *b : {in[0], in[1], in[2], in[3]}) b->setEnabled(samples->isChecked());
        formula->setEnabled(!samples->isChecked());
        m_result = samples->isChecked()
            ? FactorCalc::fromSamples(in[0]->value(), in[1]->value(), in[2]->value(), in[3]->value())
            : FactorCalc::fromFormula(formula->text());
        ok->setEnabled(m_result.problem.isEmpty());
        const auto number = [](double v) { return QString::number(v, 'g', 10); };
        answer->setText(!m_result.problem.isEmpty() ? m_result.problem
            : tr("Factor %1, offset %2").arg(number(m_result.factor), number(m_result.offset))
                + QStringLiteral("      0 → %1,   255 → %2,   65535 → %3")
                      .arg(number(m_result.offset), number(255 * m_result.factor + m_result.offset),
                           number(65535 * m_result.factor + m_result.offset)));
    };
    for (auto *b : {in[0], in[1], in[2], in[3]}) connect(b, &QDoubleSpinBox::valueChanged, this, refresh);
    connect(formula, &QLineEdit::textChanged, this, refresh);
    connect(samples, &QRadioButton::toggled, this, refresh);
    refresh();
}
