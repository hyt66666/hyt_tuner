/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

// Shared helpers for the map-editing tests: a synthetic ROM with known maps.
#pragma once

#include <QDebug>
#include <cmath>
#include "edit/MapGrid.h"
#include "mapvaluecodec.h"

static int failures = 0, passes = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { qCritical() << "FAIL:" << msg << "(line" << __LINE__ << ")"; ++failures; } \
    else { ++passes; } \
} while (0)

inline int finish()
{
    qDebug() << passes << "passed," << failures << "failed";
    return failures ? 1 : 0;
}
inline bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }

inline AxisInfo axisAt(uint32_t address, int count, double factor = 1.0)
{
    AxisInfo a;
    a.ptsAddress = address;
    a.ptsCount = count;
    a.ptsDataSize = 2;
    a.hasPtsAddress = true;
    a.hasScaling = true;
    a.scaling.type = CompuMethod::Type::Linear;
    a.scaling.linA = factor;
    return a;
}

// 16-bit unsigned map with its cells at `address`.
inline MapInfo mapAt(const QString &name, uint32_t address, int cols, int rows, double factor = 1.0)
{
    MapInfo m;
    m.name = name;
    m.type = rows > 1 ? "MAP" : "CURVE";
    m.address = address;
    m.dimensions = {cols, rows};
    m.dataSize = 2;
    m.length = cols * rows * 2;
    m.hasScaling = true;
    m.scaling.type = CompuMethod::Type::Linear;
    m.scaling.linA = factor;
    return m;
}

inline void put(QByteArray &rom, const MapInfo &m, int r, int c, double physical,
                ByteOrder bo = ByteOrder::BigEndian)
{
    const QByteArray b = MapValueCodec::physicalToBytes(physical, m, bo).rawBytes;
    rom.replace(int(mapgrid::cellOffset(m, r, c)), b.size(), b);
}
inline double get(const QByteArray &rom, const MapInfo &m, int r, int c,
                  ByteOrder bo = ByteOrder::BigEndian)
{
    return MapValueCodec::decode(rom, mapgrid::cellOffset(m, r, c), m, bo).physicalValue;
}
inline void putAxis(QByteArray &rom, const AxisInfo &a, const QVector<double> &v,
                    ByteOrder bo = ByteOrder::BigEndian)
{
    const MapInfo m = mapgrid::axisAsMap(a, v.size());
    for (int i = 0; i < v.size(); ++i) put(rom, m, 0, i, v[i], bo);
}
inline void applyPatches(QByteArray &rom, const mapgrid::Patches &patches)
{
    for (const auto &p : patches) rom.replace(p.first, p.second.size(), p.second);
}
