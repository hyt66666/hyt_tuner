/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QVector>
#include "MapGrid.h"

// ECUs often hold the same map several times.  Editing one of them changes
// nothing while the ECU uses another, so the edits have to go into all.
namespace twins {

struct Twin {
    MapInfo map;                // the reference's cells at the place of the copy
    bool    known = false;      // the project has a map there, `map` has its name
    double  difference = 0;     // 0 = identical in the original ROM; mean over the value range
    bool    sameAxes = true;    // false: a known map with other breakpoints
    bool    edited = false;     // already differs from the original
    bool    plain = false;      // a single value or so: being equal proves little
};

// Copies of `reference` in the original ROM, best first.  `maps` are the maps
// known so far; places nobody knows are found too, unless the map is so plain
// that a match would mean nothing.
QVector<Twin> find(const QByteArray &original, const QByteArray &current, const MapInfo &reference,
                   const QVector<MapInfo> &maps, ByteOrder order, double tolerance);

struct Transfer {
    mapgrid::Patches patches;
    int changed = 0, clamped = 0;
};
// The cells edited in `reference`, for one copy.  With `asDifference` the copy
// keeps its own values and moves by the same steps.  Based on the original
// ROM, so doing it twice gives the same result.
Transfer transfer(const QByteArray &original, const QByteArray &current, const MapInfo &reference,
                  const MapInfo &twin, ByteOrder order, bool asDifference);

} // namespace twins
