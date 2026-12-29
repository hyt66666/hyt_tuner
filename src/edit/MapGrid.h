/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QPair>
#include <QVector>
#include "romdata.h"

// Read access to a map as a row-major grid of physical values, independent of
// storage order (columnMajor), data type and byte order.  Shared by the batch,
// axis, transfer, overlay, safety and report features so they all agree with
// the map editor on which byte belongs to which cell.
namespace mapgrid {

using Patches = QVector<QPair<int, QByteArray>>;

constexpr int kMaxDim = 256;     // same limit as the map editor

int cellWidth(const MapInfo &m);
inline int columns(const MapInfo &m) { return qMax(1, m.dimensions.x); }
inline int rows(const MapInfo &m)    { return qMax(1, m.dimensions.y); }

// True when the dimensions are sane and every cell lies inside the ROM.
bool fits(const QByteArray &rom, const MapInfo &m);

// File offset of a cell; row/col are native (dimensions.y / dimensions.x).
uint32_t cellOffset(const MapInfo &m, int row, int col);

struct Grid {
    int cols = 0, rows = 0;
    QVector<double> v;                 // row-major physical values, may hold NaN
    bool isValid() const { return !v.isEmpty(); }
    double at(int r, int c) const { return v[r * cols + c]; }
    double &at(int r, int c) { return v[r * cols + c]; }
};
Grid load(const QByteArray &rom, const MapInfo &m, ByteOrder projectBO);

// Views an axis stored in ROM as a 1-D map, so MapValueCodec can be used for it.
MapInfo axisAsMap(const AxisInfo &a, int count);
// Physical breakpoints; empty when the axis has none or lies outside the ROM.
QVector<double> axisValues(const QByteArray &rom, const AxisInfo &a, int count,
                           ByteOrder projectBO);

// +1 strictly rising, -1 strictly falling, 0 neither (or fewer than 2 points).
int direction(const QVector<double> &axis);

// Bilinear lookup of `g` (defined on xs × ys) at one point.  Outside the axis
// range the edge value is held, which is what the ECU does.  An empty axis
// means "one row/column"; it is then ignored.
double lookup(const Grid &g, const QVector<double> &xs, const QVector<double> &ys,
              double x, double y);

} // namespace mapgrid
