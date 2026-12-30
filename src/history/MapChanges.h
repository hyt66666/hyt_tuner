/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "RomHistory.h"
#include "romdata.h"

// What the difference between two states of a ROM means: which maps, which
// cells, from which value to which.
namespace mapchanges {

struct Cell {
    int     row = 0, col = 0;
    double  before = 0, after = 0;        // physical, may be NaN
    QString beforeText, afterText;
};
enum class Part { Values, XAxis, YAxis };
struct Map {
    MapInfo       map;
    Part          part = Part::Values;
    int           changed = 0;            // cells
    double        low = 0, high = 0;      // smallest and largest change in percent
    bool          hasPercent = false;
    QVector<Cell> cells;                  // the first kMaxCells
};
struct Bytes {                            // that belong to no known map
    int        offset = 0;
    QByteArray before, after;
};
struct Result {
    QVector<Map>   maps;
    QVector<Bytes> other;
    int            bytes = 0;             // different ones, all together
};
constexpr int kMaxCells = 256;

// `maps` come first, `found` (detected, without a definition) only explain
// what is left.
Result compare(const QByteArray &before, const QByteArray &after, const QVector<MapInfo> &maps,
               const QVector<MapInfo> &found, ByteOrder order);

// Only the names, for the list.
QStringList names(const RomHistory::Patches &patches, const QVector<MapInfo> &maps,
                  const QVector<MapInfo> &found);

// The bytes of a part of a map: offset and length, empty when it has none.
QPair<qint64, qint64> range(const MapInfo &map, Part part);

} // namespace mapchanges
