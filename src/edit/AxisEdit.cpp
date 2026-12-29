/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "AxisEdit.h"
#include "mapvaluecodec.h"

#include <QSet>
#include <cmath>

namespace {
const AxisInfo &axisOf(const MapInfo &m, AxisEdit::Which w)
{
    return w == AxisEdit::Which::X ? m.xAxis : m.yAxis;
}
int countOf(const MapInfo &m, AxisEdit::Which w)
{
    return w == AxisEdit::Which::X ? mapgrid::columns(m) : mapgrid::rows(m);
}
bool inRom(const AxisInfo &a) { return a.hasPtsAddress && a.fixedValues.isEmpty(); }
} // namespace

QString AxisEdit::blocker(const QByteArray &rom, const MapInfo &map, Which which, ByteOrder bo)
{
    const AxisInfo &a = axisOf(map, which);
    const int n = countOf(map, which);
    if (n < 2) return tr("This axis has only one point");
    if (!a.fixedValues.isEmpty())
        return tr("These breakpoints are fixed in the ECU program and are not stored in the ROM");
    if (!a.hasPtsAddress) return tr("The ROM address of this axis is not known");
    const QVector<double> v = mapgrid::axisValues(rom, a, n, bo);
    if (v.isEmpty()) return tr("The axis lies outside the ROM");
    if (!mapgrid::direction(v))
        return tr("The stored breakpoints are not in ascending or descending order — "
                  "the axis address or data type is probably wrong");
    if (!mapgrid::fits(rom, map)) return tr("The map lies outside the ROM or is too large");
    return {};
}

AxisEdit::Result AxisEdit::compute(const QByteArray &rom, const QVector<MapInfo> &projectMaps,
                                   const MapInfo &map, Which which, ByteOrder bo,
                                   const QVector<double> &newAxis, bool keepShape)
{
    Result res;
    res.problem = blocker(rom, map, which, bo);
    if (!res.problem.isEmpty()) return res;

    const AxisInfo &axis = axisOf(map, which);
    const int n = countOf(map, which);
    if (newAxis.size() != n) {
        res.problem = tr("The number of breakpoints cannot change");
        return res;
    }
    const QVector<double> old = mapgrid::axisValues(rom, axis, n, bo);
    const MapInfo axisMap = mapgrid::axisAsMap(axis, n);
    const int width = mapgrid::cellWidth(axisMap);

    // ── Breakpoints ──────────────────────────────────────────────────────
    QByteArray work = rom;
    for (int i = 0; i < n; ++i) {
        if (newAxis[i] == old[i]) continue;
        const CodecResult enc = MapValueCodec::physicalToBytes(newAxis[i], axisMap, bo);
        if (enc.status != CodecStatus::Ok) {
            res.problem = tr("Breakpoint %1 does not fit the data type of the axis").arg(i + 1);
            return res;
        }
        const int off = int(mapgrid::cellOffset(axisMap, 0, i));
        if (work.mid(off, width) == enc.rawBytes) continue;
        work.replace(off, width, enc.rawBytes);
        res.patches.append({off, enc.rawBytes});
    }
    res.axis = mapgrid::axisValues(work, axis, n, bo);
    if (mapgrid::direction(res.axis) != mapgrid::direction(old)) {
        res.problem = tr("Breakpoints must stay in order and may not repeat "
                         "(they are rounded to what the ROM can store)");
        res.patches.clear();
        return res;
    }

    // ── Maps that read these breakpoints ─────────────────────────────────
    const qint64 axisStart = axis.ptsAddress, axisEnd = axisStart + qint64(n) * width;
    auto touches = [&](const MapInfo &m, Which w) {
        const AxisInfo &a = axisOf(m, w);
        if (!inRom(a)) return false;
        const qint64 s = a.ptsAddress;
        const qint64 e = s + qint64(countOf(m, w)) * mapgrid::cellWidth(mapgrid::axisAsMap(a, 1));
        return s < axisEnd && e > axisStart;
    };
    QVector<MapInfo> users{map};
    QSet<uint32_t> seen{map.cellDataStart()};
    for (const MapInfo &m : projectMaps) {
        if (seen.contains(m.cellDataStart())) continue;
        if (!touches(m, Which::X) && !touches(m, Which::Y)) continue;
        seen.insert(m.cellDataStart());
        users.append(m);
        res.maps << m.name;
    }

    res.before = res.after = mapgrid::load(rom, map, bo);
    if (!keepShape || res.patches.isEmpty()) return res;

    for (int u = 0; u < users.size(); ++u) {
        const MapInfo &m = users[u];
        const int cols = mapgrid::columns(m), rows = mapgrid::rows(m);
        const mapgrid::Grid g = mapgrid::load(rom, m, bo);
        // Only the axis that moved takes part; the other one is index-to-index.
        const bool moveX = touches(m, Which::X), moveY = touches(m, Which::Y);
        QVector<double> oldX, newX, oldY, newY;
        if (moveX) {
            oldX = mapgrid::axisValues(rom, m.xAxis, cols, bo);
            newX = mapgrid::axisValues(work, m.xAxis, cols, bo);
        }
        if (moveY) {
            oldY = mapgrid::axisValues(rom, m.yAxis, rows, bo);
            newY = mapgrid::axisValues(work, m.yAxis, rows, bo);
        }
        const bool usable = g.isValid()
            && (!moveX || cols == 1 || (mapgrid::direction(oldX) && mapgrid::direction(newX)))
            && (!moveY || rows == 1 || (mapgrid::direction(oldY) && mapgrid::direction(newY)));
        if (!usable) {
            if (u == 0) { res.problem = tr("The map cannot be read"); res.patches.clear(); return res; }
            res.notConverted << m.name;
            continue;
        }
        if (!moveX) for (int c = 0; c < cols; ++c) { oldX << c; newX << c; }
        if (!moveY) for (int r = 0; r < rows; ++r) { oldY << r; newY << r; }

        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                if (oldX[c] == newX[c] && oldY[r] == newY[r]) continue;   // breakpoint kept
                const double v = mapgrid::lookup(g, oldX, oldY, newX[c], newY[r]);
                const CodecResult enc = MapValueCodec::physicalToBytes(v, m, bo);
                if (!enc.isUsable()) continue;
                const int off = int(mapgrid::cellOffset(m, r, c));
                if (rom.mid(off, enc.rawBytes.size()) == enc.rawBytes) continue;
                res.patches.append({off, enc.rawBytes});
                ++res.cellsChanged;
                if (enc.needsConfirmation()) ++res.cellsClamped;
            }
        }
    }
    QByteArray final = rom;
    for (const auto &p : res.patches) final.replace(p.first, p.second.size(), p.second);
    res.after = mapgrid::load(final, map, bo);
    return res;
}
