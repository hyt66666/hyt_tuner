/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QCoreApplication>
#include <QString>

// Works out  value = raw × factor + offset  from what is known about a map.
class FactorCalc {
    Q_DECLARE_TR_FUNCTIONS(FactorCalc)
public:
    struct Result {
        QString problem;            // non-empty: no result
        double  factor = 1, offset = 0;
    };
    // Two raw numbers and the values they stand for.
    static Result fromSamples(double raw1, double value1, double raw2, double value2);
    // A formula in x, e.g. (x - 128) * 0.75
    static Result fromFormula(const QString &text);
};
