/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QCoreApplication>
#include <QPoint>
#include "Formula.h"
#include "MapGrid.h"

// Applies one arithmetic operation to the cells of a map, in physical units.
// Pure: it returns what would be written, so callers can preview it first.
class BatchEdit {
    Q_DECLARE_TR_FUNCTIONS(BatchEdit)
public:
    enum class Op { Percent, Add, Set, RawAdd, Formula, Restore };

    struct Request {
        Op      op = Op::Percent;
        double  value = 0.0;             // Percent / Add / Set / RawAdd
        ::Formula formula;               // Formula
        bool    hasMin = false, hasMax = false;
        double  min = 0.0, max = 0.0;    // applied after the operation
    };

    struct Cell {
        int      row = 0, col = 0;
        uint32_t offset = 0;
        double   before = 0, after = 0;  // `after` is what the ROM will really hold
        QByteArray oldBytes, newBytes;
        bool     clamped = false;        // did not fit the data type
    };

    struct Result {
        QString       problem;           // non-empty: nothing can be written
        QVector<Cell> cells;             // every cell that was calculated
        int changed = 0, clamped = 0;
        int skipped = 0;                 // no result (NaN, division by zero)
        double oldMin = 0, oldMax = 0, newMin = 0, newMax = 0;
        mapgrid::Patches patches() const;     // changed cells only
    };

    // `cells` holds native (col, row) positions; empty means the whole map.
    static Result compute(const QByteArray &rom, const QByteArray &original,
                          const MapInfo &map, ByteOrder projectBO,
                          const Request &request, const QVector<QPoint> &cells = {});
};
