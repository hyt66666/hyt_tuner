/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "FactorCalc.h"
#include "Formula.h"

#include <cmath>

FactorCalc::Result FactorCalc::fromSamples(double raw1, double value1, double raw2, double value2)
{
    Result r;
    if (raw1 == raw2) {
        r.problem = tr("The two raw numbers must differ");
        return r;
    }
    r.factor = (value2 - value1) / (raw2 - raw1);
    r.offset = value1 - raw1 * r.factor;
    if (r.factor == 0) r.problem = tr("The two values must differ");
    return r;
}

FactorCalc::Result FactorCalc::fromFormula(const QString &text)
{
    Result r;
    Formula f;
    if (!f.parse(text)) {
        r.problem = f.errorString();
        return r;
    }
    for (auto v : {Formula::Original, Formula::XAxis, Formula::YAxis, Formula::Col, Formula::Row}) {
        if (!f.uses(v)) continue;
        r.problem = tr("Only x, the raw number, can be used here");
        return r;
    }
    const auto at = [&](double x) {
        Formula::Inputs in;
        in.v[Formula::X] = x;
        return f.evaluate(in);
    };
    r.offset = at(0);
    r.factor = at(1) - r.offset;
    for (double x : {-129.0, -1.0, 2.0, 7.0, 255.0, 1000.0, 65535.0}) {
        const double want = x * r.factor + r.offset;
        if (std::abs(at(x) - want) <= 1e-7 * (1 + std::abs(want))) continue;
        r.problem = tr("This formula is not a factor and an offset");
        return r;
    }
    if (r.factor == 0) r.problem = tr("The result does not depend on x");
    return r;
}
