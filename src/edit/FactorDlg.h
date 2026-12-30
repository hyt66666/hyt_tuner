/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include "FactorCalc.h"

// Asks for two known values or a formula and works out factor and offset.
class FactorDlg : public QDialog {
    Q_OBJECT
public:
    explicit FactorDlg(QWidget *parent = nullptr);
    double factor() const { return m_result.factor; }
    double offset() const { return m_result.offset; }

private:
    FactorCalc::Result m_result;
};
