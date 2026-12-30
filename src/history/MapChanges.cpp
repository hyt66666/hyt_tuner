/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "MapChanges.h"
#include "edit/MapGrid.h"
#include "mapvaluecodec.h"

#include <cmath>

namespace mapchanges {

static const AxisInfo &axisOf(const MapInfo &map, Part part)
{
    return part == Part::XAxis ? map.xAxis : map.yAxis;
}

static MapInfo cellsOf(const MapInfo &map, Part part)
{
    if (part == Part::Values) return map;
    const int count = part == Part::XAxis ? mapgrid::columns(map) : mapgrid::rows(map);
    const AxisInfo &a = axisOf(map, part);
    return mapgrid::axisAsMap(a, a.ptsCount > 0 ? qMin(a.ptsCount, count) : count);
}

QPair<qint64, qint64> range(const MapInfo &map, Part part)
{
    if (part == Part::Values) return {map.cellDataStart(), map.cellDataLength()};
    const AxisInfo &a = axisOf(map, part);
    const int count = part == Part::XAxis ? mapgrid::columns(map) : mapgrid::rows(map);
    if (!a.hasPtsAddress || count < 2) return {0, 0};
    const MapInfo m = cellsOf(map, part);
    return {m.cellDataStart(), m.cellDataLength()};
}

static bool touches(const RomHistory::Patches &patches, const MapInfo &map, Part part)
{
    const auto r = range(map, part);
    return r.second > 0 && RomHistory::changes(patches, r.first, r.second);
}

// The part of a patch list that lies outside `done`.
static RomHistory::Patches without(const RomHistory::Patches &patches,
                                   QVector<QPair<qint64, qint64>> done)
{
    if (done.isEmpty()) return patches;
    std::sort(done.begin(), done.end());
    RomHistory::Patches out;
    int first = 0;
    qint64 longest = 0;
    for (const auto &d : done) longest = qMax(longest, d.second);
    for (const RomHistory::Patch &p : patches) {
        if (p.before.size() != p.after.size()) { out.append(p); continue; }
        while (first < done.size() && done[first].first + longest <= p.offset) ++first;
        qint64 at = p.offset;
        const qint64 end = p.offset + p.after.size();
        auto keep = [&](qint64 to) {
            const QByteArray b = p.before.mid(at - p.offset, to - at), a = p.after.mid(at - p.offset, to - at);
            if (to > at && a != b) out.append({int(at), b, a});
        };
        for (int i = first; i < done.size() && done[i].first < end; ++i) {
            if (done[i].first + done[i].second <= at) continue;
            if (done[i].first > at) keep(done[i].first);
            at = qMax(at, done[i].first + done[i].second);
        }
        if (at < end) keep(end);
    }
    return out;
}

static Map describe(const QByteArray &before, const QByteArray &after, const MapInfo &map, Part part,
                    ByteOrder order)
{
    Map out;
    out.map = map;
    out.part = part;
    const MapInfo m = cellsOf(map, part);
    if (!mapgrid::fits(before, m) || !mapgrid::fits(after, m)) return out;
    const int width = mapgrid::cellWidth(m);
    for (int r = 0; r < mapgrid::rows(m); ++r)
        for (int c = 0; c < mapgrid::columns(m); ++c) {
            const uint32_t at = mapgrid::cellOffset(m, r, c);
            if (!std::memcmp(before.constData() + at, after.constData() + at, size_t(width))) continue;
            const CodecResult b = MapValueCodec::decode(before, at, m, order);
            const CodecResult a = MapValueCodec::decode(after, at, m, order);
            if (std::abs(b.physicalValue) > 1e-9 && std::isfinite(b.physicalValue)
                && std::isfinite(a.physicalValue)) {
                const double pct = (a.physicalValue - b.physicalValue) / std::abs(b.physicalValue) * 100;
                out.low = out.hasPercent ? qMin(out.low, pct) : pct;
                out.high = out.hasPercent ? qMax(out.high, pct) : pct;
                out.hasPercent = true;
            }
            if (out.changed++ < kMaxCells)
                out.cells.append({r, c, b.physicalValue, a.physicalValue,
                                  MapValueCodec::formatPhysical(b, m), MapValueCodec::formatPhysical(a, m)});
        }
    return out;
}

Result compare(const QByteArray &before, const QByteArray &after, const QVector<MapInfo> &maps,
               const QVector<MapInfo> &found, ByteOrder order)
{
    Result out;
    RomHistory::Patches rest = RomHistory::diff(before, after);
    out.bytes = RomHistory::differentBytes(rest);
    for (const QVector<MapInfo> *list : {&maps, &found}) {
        if (rest.isEmpty()) break;
        QVector<QPair<qint64, qint64>> done;
        for (const MapInfo &m : *list)
            for (Part part : {Part::Values, Part::XAxis, Part::YAxis}) {
                if (!touches(rest, m, part)) continue;
                Map change = describe(before, after, m, part, order);
                if (!change.changed) continue;
                done.append(range(m, part));
                out.maps.append(std::move(change));
            }
        rest = without(rest, done);
    }
    for (const RomHistory::Patch &p : rest) out.other.append({p.offset, p.before, p.after});
    return out;
}

QStringList names(const RomHistory::Patches &patches, const QVector<MapInfo> &maps,
                  const QVector<MapInfo> &found)
{
    QStringList out;
    RomHistory::Patches rest = patches;
    for (const QVector<MapInfo> *list : {&maps, &found}) {
        if (rest.isEmpty()) break;
        QVector<QPair<qint64, qint64>> done;
        for (const MapInfo &m : *list) {
            bool any = false;
            for (Part part : {Part::Values, Part::XAxis, Part::YAxis})
                if (touches(rest, m, part)) { any = true; done.append(range(m, part)); }
            if (any) out.append(m.name);
        }
        rest = without(rest, done);
    }
    return out;
}

} // namespace mapchanges
