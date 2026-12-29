/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "MapGrid.h"
#include "mapvaluecodec.h"

#include <cmath>
#include <limits>

namespace mapgrid {

int cellWidth(const MapInfo &m)
{
    if (m.cellDataType >= 10 && m.cellDataType <= 13) return 8;
    return qBound(1, m.dataSize, 8);
}

bool fits(const QByteArray &rom, const MapInfo &m)
{
    if (columns(m) > kMaxDim || rows(m) > kMaxDim) return false;
    const qint64 bytes = qint64(columns(m)) * rows(m) * cellWidth(m);
    // 64-bit sum: address + offset may wrap in 32 bits on a damaged map record.
    return qint64(m.address) + m.mapDataOffset + bytes <= rom.size();
}

uint32_t cellOffset(const MapInfo &m, int row, int col)
{
    const int index = m.columnMajor ? col * rows(m) + row : row * columns(m) + col;
    return m.cellDataStart() + uint32_t(index) * uint32_t(cellWidth(m));
}

Grid load(const QByteArray &rom, const MapInfo &m, ByteOrder projectBO)
{
    Grid g;
    if (!fits(rom, m)) return g;
    g.cols = columns(m);
    g.rows = rows(m);
    g.v.resize(g.cols * g.rows);
    for (int r = 0; r < g.rows; ++r)
        for (int c = 0; c < g.cols; ++c) {
            const CodecResult d = MapValueCodec::decode(rom, cellOffset(m, r, c), m, projectBO);
            g.at(r, c) = d.isUsable() ? d.physicalValue
                                      : std::numeric_limits<double>::quiet_NaN();
        }
    return g;
}

MapInfo axisAsMap(const AxisInfo &a, int count)
{
    MapInfo m;
    m.address       = a.ptsAddress;
    m.dimensions    = {qMax(1, count), 1};
    m.dataSize      = a.ptsDataSize;
    m.dataSigned    = a.ptsSigned;
    m.cellDataType  = a.ptsDataType;
    m.cellBigEndian = a.ptsBigEndian;
    m.scaling       = a.scaling;
    m.hasScaling    = a.hasScaling;
    m.length        = m.dimensions.x * cellWidth(m);
    return m;
}

QVector<double> axisValues(const QByteArray &rom, const AxisInfo &a, int count,
                           ByteOrder projectBO)
{
    if (count < 1) return {};
    if (!a.fixedValues.isEmpty()) {
        if (a.fixedValues.size() < count) return {};
        QVector<double> out = a.fixedValues.mid(0, count);
        if (a.hasScaling)
            for (double &v : out) v = a.scaling.toPhysical(v);
        return out;
    }
    if (!a.hasPtsAddress || (a.ptsCount > 0 && a.ptsCount < count)) return {};
    const Grid g = load(rom, axisAsMap(a, count), projectBO);
    for (double v : g.v)
        if (!std::isfinite(v)) return {};
    return g.v;
}

int direction(const QVector<double> &axis)
{
    if (axis.size() < 2) return 0;
    const int dir = axis[1] > axis[0] ? 1 : -1;
    for (int i = 1; i < axis.size(); ++i)
        if (!((axis[i] - axis[i - 1]) * dir > 0)) return 0;
    return dir;
}

namespace {
// Index of the left neighbour and the fraction towards the next point.
void locate(const QVector<double> &axis, double p, int *idx, double *frac)
{
    *idx = 0;
    *frac = 0.0;
    const int n = axis.size();
    if (n < 2) return;
    const bool rising = axis.last() > axis.first();
    auto before = [&](double a, double b) { return rising ? a <= b : a >= b; };
    if (before(p, axis.first())) return;
    if (before(axis.last(), p)) { *idx = n - 1; return; }
    int i = 0;
    while (i + 2 < n && before(axis[i + 1], p)) ++i;
    const double span = axis[i + 1] - axis[i];
    *idx = i;
    *frac = span != 0.0 ? (p - axis[i]) / span : 0.0;
}
} // namespace

double lookup(const Grid &g, const QVector<double> &xs, const QVector<double> &ys,
              double x, double y)
{
    int c = 0, r = 0;
    double fc = 0, fr = 0;
    locate(xs, x, &c, &fc);
    locate(ys, y, &r, &fr);
    c = qBound(0, c, g.cols - 1);
    r = qBound(0, r, g.rows - 1);
    // Zero-weight neighbours are not touched, so a NaN next door cannot leak in.
    auto mix = [](double a, double b, double f) { return f == 0.0 ? a : a + (b - a) * f; };
    const int c1 = qMin(c + 1, g.cols - 1), r1 = qMin(r + 1, g.rows - 1);
    const double top = mix(g.at(r, c), g.at(r, c1), fc);
    return fr == 0.0 ? top : mix(top, mix(g.at(r1, c), g.at(r1, c1), fc), fr);
}

} // namespace mapgrid
