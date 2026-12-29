/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QCoreApplication>
#include <QStringList>
#include "MapGrid.h"

// Moves the breakpoints of an axis stored in the ROM.  With `keepShape` the
// cells of every map that uses the axis are interpolated onto the new
// breakpoints, so the ECU looks up (almost) the same values as before.
class AxisEdit {
    Q_DECLARE_TR_FUNCTIONS(AxisEdit)
public:
    enum class Which { X, Y };

    struct Result {
        QString          problem;         // non-empty: nothing can be written
        QVector<double>  axis;            // new breakpoints as the ROM stores them
        mapgrid::Patches patches;         // axis + cells
        QStringList      maps;            // other maps that use the same axis
        QStringList      notConverted;    // …of which these could not be converted
        int              cellsChanged = 0;
        int              cellsClamped = 0;
        mapgrid::Grid    before, after;   // the edited map
    };

    // Empty string when the axis can be edited, otherwise the reason why not.
    static QString blocker(const QByteArray &rom, const MapInfo &map, Which which, ByteOrder bo);

    static Result compute(const QByteArray &rom, const QVector<MapInfo> &projectMaps,
                          const MapInfo &map, Which which, ByteOrder bo,
                          const QVector<double> &newAxis, bool keepShape);
};
