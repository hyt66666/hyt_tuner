/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "TwinMaps.h"
#include "mapvaluecodec.h"

#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>

namespace twins {

static double rawAt(const QByteArray &rom, const MapInfo &m, int cell, ByteOrder order)
{
    const int cols = mapgrid::columns(m);
    return MapValueCodec::decode(rom, mapgrid::cellOffset(m, cell / cols, cell % cols), m, order).rawValue;
}

static bool sameShape(const MapInfo &a, const MapInfo &b)
{
    return mapgrid::columns(a) == mapgrid::columns(b) && mapgrid::rows(a) == mapgrid::rows(b);
}

QVector<Twin> find(const QByteArray &original, const QByteArray &current, const MapInfo &reference,
                   const QVector<MapInfo> &maps, ByteOrder order, double tolerance)
{
    QVector<Twin> found;
    if (!mapgrid::fits(original, reference) || current.size() != original.size()) return found;
    const int width = mapgrid::cellWidth(reference), home = int(reference.cellDataStart());
    const int cells = mapgrid::columns(reference) * mapgrid::rows(reference), length = cells * width;

    // The reference's cells at another place, compared in storage order.
    MapInfo there = reference;
    there.columnMajor = false;
    QVector<double> want(cells);
    double lo = std::numeric_limits<double>::max(), hi = -lo;
    QSet<double> distinct;
    for (int i = 0; i < cells; ++i) {
        want[i] = rawAt(original, there, i, order);
        if (!std::isfinite(want[i])) return found;
        lo = qMin(lo, want[i]);
        hi = qMax(hi, want[i]);
        distinct.insert(want[i]);
    }
    const bool plain = distinct.size() < 4 || cells < 8;
    there.mapDataOffset = 0;
    const double allowed = tolerance * (hi - lo) * cells;

    const auto axes = [&](const MapInfo &m) {
        return qMakePair(mapgrid::axisValues(original, m.xAxis, mapgrid::columns(m), order),
                         mapgrid::axisValues(original, m.yAxis, mapgrid::rows(m), order));
    };
    const auto differ = [](const QVector<double> &a, const QVector<double> &b) {
        return !a.isEmpty() && !b.isEmpty() && a != b;
    };
    const auto homeAxes = axes(reference);

    QVector<Twin> candidates;
    QSet<int> seen;
    const auto look = [&](int at) {
        if (at < 0 || at + length > original.size() || std::abs(at - home) < length || seen.contains(at)) return;
        there.address = uint32_t(at);
        double sum = 0;
        for (int i = 0; i < cells; ++i) {
            sum += std::abs(rawAt(original, there, i, order) - want[i]);
            if (!(sum <= allowed)) return;
        }
        seen.insert(at);

        Twin t;
        t.map = reference;
        t.map.address = uint32_t(at);
        t.map.rawAddress = reference.rawAddress - reference.address + uint32_t(at);
        t.map.mapDataOffset = 0;
        t.map.length = length;
        t.map.name.clear();
        t.map.xAxis = t.map.yAxis = AxisInfo();
        t.difference = hi > lo ? sum / ((hi - lo) * cells) : 0;
        t.plain = plain;
        t.edited = original.mid(at, length) != current.mid(at, length);
        for (const MapInfo &m : maps) {
            if (int(m.cellDataStart()) != at || !sameShape(m, reference)) continue;
            const auto its = axes(m);
            t.known = true;
            t.map.name = m.name;
            t.map.xAxis = m.xAxis;
            t.map.yAxis = m.yAxis;
            t.sameAxes = !differ(its.first, homeAxes.first) && !differ(its.second, homeAxes.second);
            break;
        }
        candidates.append(t);
    };

    for (const MapInfo &m : maps)
        if (sameShape(m, reference) && mapgrid::cellWidth(m) == width) look(int(m.cellDataStart()));
    if (!plain) {
        // Two cells rule out nearly every address before look() does the rest.
        const double first = want[0], middle = want[cells / 2];
        for (int at = 0; at + length <= original.size(); at += qMin(width, 2)) {
            there.address = uint32_t(at);
            if (std::abs(rawAt(original, there, 0, order) - first)
                + std::abs(rawAt(original, there, cells / 2, order) - middle) <= allowed) look(at);
        }
    }

    std::stable_sort(candidates.begin(), candidates.end(), [](const Twin &a, const Twin &b) {
        return a.difference != b.difference ? a.difference < b.difference : a.known && !b.known;
    });
    for (const Twin &t : std::as_const(candidates)) {
        const bool clear = std::none_of(found.cbegin(), found.cend(), [&](const Twin &o) {
            return std::abs(int(o.map.address) - int(t.map.address)) < length;
        });
        if (clear) found.append(t);                             // copies cannot overlap
    }
    return found;
}

Transfer transfer(const QByteArray &original, const QByteArray &current, const MapInfo &reference,
                  const MapInfo &twin, ByteOrder order, bool asDifference)
{
    Transfer out;
    if (!mapgrid::fits(original, reference) || !mapgrid::fits(original, twin)
        || current.size() != original.size() || !sameShape(reference, twin)) return out;
    const int cols = mapgrid::columns(reference), cells = cols * mapgrid::rows(reference);
    for (int i = 0; i < cells; ++i) {
        const double before = rawAt(original, reference, i, order), after = rawAt(current, reference, i, order);
        if (before == after) continue;
        const double raw = asDifference ? rawAt(original, twin, i, order) + (after - before) : after;
        const CodecResult r = MapValueCodec::rawToBytes(raw, twin, order);
        if (!r.isUsable()) continue;
        if (r.needsConfirmation()) ++out.clamped;
        const int at = int(mapgrid::cellOffset(twin, i / cols, i % cols));
        if (current.mid(at, r.rawBytes.size()) == r.rawBytes) continue;
        out.patches.append({at, r.rawBytes});
        ++out.changed;
    }
    return out;
}

} // namespace twins
