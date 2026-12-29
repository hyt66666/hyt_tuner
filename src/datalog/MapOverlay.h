/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QCoreApplication>
#include <QVector>
#include "ChannelAlias.h"
#include "LogTable.h"
#include "PullDetector.h"
#include "edit/MapGrid.h"

namespace datalog {

// Projects a datalog onto the cells of a map: which cells did the engine use,
// and what did a logged channel read there.  Read-only by design.
class MapOverlay {
    Q_DECLARE_TR_FUNCTIONS(MapOverlay)
public:
    // One logged quantity.  Several columns (cylinders) are merged by keeping,
    // per sample, the value furthest away from zero.
    struct Channel {
        QVector<int> columns;
        double factor = 1.0;            // log unit → map unit
        bool isValid() const { return !columns.isEmpty(); }
    };

    struct Cell {
        int    count = 0;
        double min = 0, max = 0, sum = 0;
        double timeMin = 0, timeMax = 0;    // ms, when min / max were logged
        double mean() const { return count ? sum / count : 0.0; }
    };

    struct Result {
        int cols = 0, rows = 0;
        QVector<Cell> cells;            // row-major
        int used = 0;                   // samples that landed in a cell
        int outside = 0;                // …of which beyond the first/last breakpoint
        const Cell &at(int r, int c) const { return cells[r * cols + c]; }
    };

    // Each sample counts for the nearest breakpoint.  An empty `ys` means a
    // curve; `value` may be invalid when only the hit count matters.
    // `pulls` non-null restricts the samples to these row ranges.
    static Result compute(const LogTable &log, const QVector<double> &xs, const QVector<double> &ys,
                          const Channel &x, const Channel &y, const Channel &value,
                          const QVector<Pull> *pulls = nullptr);

    // Best guess for the channel that feeds an axis; Signal::Unknown if unsure.
    static Signal guessSignal(const QString &inputName, const QString &unit);
    // Converts between compatible units (psi → bar, hPa → mbar …); 1 if unknown.
    static double unitFactor(const QString &from, const QString &to);
};

} // namespace datalog
