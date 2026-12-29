/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "MapLocator.h"
#include "MapGrid.h"

#include <QSet>
#include <algorithm>
#include <cmath>
#include <cstring>

using mapgrid::Grid;

// ── RomIndex ─────────────────────────────────────────────────────────────────

RomIndex::RomIndex(const QByteArray &rom) : m_rom(rom)
{
    const qsizetype n = rom.size() - kKey + 1;
    if (n <= 0) return;
    m_bits = 12;
    while (m_bits < 20 && (qsizetype(1) << m_bits) < n) ++m_bits;
    m_start.fill(0, (1 << m_bits) + 1);
    const char *p = rom.constData();
    for (qsizetype i = 0; i < n; ++i) ++m_start[bucket(p + i) + 1];
    for (int b = 1; b < m_start.size(); ++b) m_start[b] += m_start[b - 1];
    QVector<quint32> next = m_start;
    m_offsets.resize(n);
    for (qsizetype i = 0; i < n; ++i) m_offsets[next[bucket(p + i)]++] = quint32(i);
}

quint32 RomIndex::bucket(const char *p) const
{
    quint64 v;
    std::memcpy(&v, p, sizeof v);
    return quint32((v * 0x9E3779B97F4A7C15ull) >> (64 - m_bits));
}

QVector<qint64> RomIndex::find(const QByteArray &bytes, int limit) const
{
    QVector<qint64> out;
    if (bytes.isEmpty() || bytes.size() > m_rom.size()) return out;
    if (bytes.size() < kKey) {
        for (qsizetype p = m_rom.indexOf(bytes); p >= 0 && out.size() < limit; p = m_rom.indexOf(bytes, p + 1))
            out.append(p);
        return out;
    }
    // Look the sequence up by its rarest window.
    int best = 0;
    quint32 bestCount = ~0u;
    const int step = qMax(1, int(bytes.size() - kKey) / 32);
    for (int i = 0; i + kKey <= bytes.size() && bestCount > 1; i += step) {
        const quint32 b = bucket(bytes.constData() + i), count = m_start[b + 1] - m_start[b];
        if (count < bestCount) { bestCount = count; best = i; }
    }
    const quint32 b = bucket(bytes.constData() + best);
    for (quint32 k = m_start[b]; k < m_start[b + 1] && out.size() < limit; ++k) {
        const qint64 at = qint64(m_offsets[k]) - best;
        if (at >= 0 && at + bytes.size() <= m_rom.size()
            && std::memcmp(m_rom.constData() + at, bytes.constData(), size_t(bytes.size())) == 0)
            out.append(at);
    }
    return out;
}

// ── MapLocator ───────────────────────────────────────────────────────────────

namespace {

bool sameBytes(const QByteArray &a, qint64 at, const QByteArray &bytes)
{
    return at >= 0 && at + bytes.size() <= a.size()
        && std::memcmp(a.constData() + at, bytes.constData(), size_t(bytes.size())) == 0;
}

// First byte of the record: its start address or an axis stored right in front.
uint32_t recordStart(const MapInfo &m)
{
    uint32_t start = qMin(m.address, m.cellDataStart());
    for (int pass = 0; pass < 2; ++pass)
        for (const auto &[axis, count] : {std::pair(&m.xAxis, mapgrid::columns(m)),
                                          std::pair(&m.yAxis, mapgrid::rows(m))}) {
            if (!axis->hasPtsAddress || !axis->fixedValues.isEmpty() || axis->ptsAddress >= start) continue;
            const uint32_t end = axis->ptsAddress
                + uint32_t(count * mapgrid::cellWidth(mapgrid::axisAsMap(*axis, 1)));
            if (end <= start && start - end <= 4) start = axis->ptsAddress;
        }
    return start;
}

// Do two versions of a map look like the same map?  Correlation of the cells
// plus a comparable value range.
bool similarShape(const Grid &a, const Grid &b)
{
    if (!a.isValid() || a.v.size() != b.v.size()) return false;
    const int n = a.v.size();
    double ma = 0, mb = 0;
    for (int i = 0; i < n; ++i) {
        if (!std::isfinite(a.v[i]) || !std::isfinite(b.v[i])) return false;
        ma += a.v[i] / n;
        mb += b.v[i] / n;
    }
    double saa = 0, sbb = 0, sab = 0;
    for (int i = 0; i < n; ++i) {
        saa += (a.v[i] - ma) * (a.v[i] - ma);
        sbb += (b.v[i] - mb) * (b.v[i] - mb);
        sab += (a.v[i] - ma) * (b.v[i] - mb);
    }
    if (n < 6 || saa <= 0 || sbb <= 0) return false;
    const double spread = std::sqrt(sbb / saa);
    return sab / std::sqrt(saa * sbb) > 0.95 && spread > 0.6 && spread < 1.6;
}

} // namespace

int MapLocator::cellBytes(const MapInfo &m)
{
    return mapgrid::columns(m) * mapgrid::rows(m) * mapgrid::cellWidth(m);
}

QByteArray MapLocator::signature(const QByteArray &rom, const MapInfo &m)
{
    const uint32_t start = recordStart(m);
    return rom.mid(start, qint64(m.cellDataStart()) - start + cellBytes(m));
}

bool MapLocator::distinctive(const QByteArray &bytes)
{
    if (bytes.size() < 16) return false;
    QSet<char> seen;
    for (char c : bytes) {
        seen.insert(c);
        if (seen.size() >= 6) return true;
    }
    return false;
}

MapLocator::MapLocator(const Side &source, const QVector<MapInfo> &sourceMaps,
                       const RomIndex &target, ByteOrder targetOrder)
    : m_src(source), m_tgt(target), m_tgtOrder(targetOrder), m_sorted(sourceMaps)
{
    std::sort(m_sorted.begin(), m_sorted.end(), [](const MapInfo &a, const MapInfo &b) {
        return a.address < b.address;
    });
}

MapLocator::Hit MapLocator::find(const MapInfo &m)
{
    const QByteArray sig = signature(m_src.rom, m);
    const qint64 start = recordStart(m), lead = qint64(m.address) - start;
    const qint64 end = qint64(m.cellDataStart()) + cellBytes(m);
    const std::optional<qint64> below = neighbour(uint32_t(start), end, -1),
                                above = neighbour(uint32_t(start), end, +1);
    const bool agree = below && above && *below == *above;
    auto hit = [&](qint64 sigAt, int score) {
        Hit h;
        h.found = true;
        h.address = sigAt + lead;
        h.score = score;
        h.confirmed = agree && sigAt == start + *below;
        return h;
    };

    if (agree && sameBytes(m_tgt.rom(), start + *below, sig)) return hit(start + *below, 100);
    // A few bytes occur everywhere; only the neighbours can place them.
    const QVector<qint64> pos = sig.size() < 8 ? QVector<qint64>() : m_tgt.find(sig, 200);
    if (pos.size() == 1) {
        Hit h = hit(pos[0], distinctive(sig) ? 90 : 50);
        const qint64 delta = pos[0] - start;
        if ((below && *below == delta) || (above && *above == delta))
            h.score = qMax(h.score, 90);
        else if (agree)
            { h.score = 50; h.elsewhere = true; }
        return h;
    }
    if (pos.size() > 1) {
        // Several identical copies: only a neighbour can tell them apart.
        for (const auto &d : {below, above})
            if (d && pos.contains(start + *d)) return hit(start + *d, 85);
        Hit h = hit(pos[0], 20);
        h.copies = true;
        return h;
    }

    // The factory data itself differs between the two versions.
    const Grid before = mapgrid::load(m_src.rom, m, m_src.byteOrder);
    auto alikeAt = [&](qint64 sigAt) {
        MapInfo t = m;
        t.address = uint32_t(sigAt + lead);
        return sigAt >= 0 && mapgrid::fits(m_tgt.rom(), t)
            && similarShape(before, mapgrid::load(m_tgt.rom(), t, m_tgtOrder));
    };
    const QByteArray front = sig.first(qint64(m.cellDataStart()) - start);
    Hit h;
    if (below || above) {
        const qint64 at = start + (below ? *below : *above);
        MapInfo t = m;
        t.address = uint32_t(at + lead);
        if (at >= 0 && mapgrid::fits(m_tgt.rom(), t)) {
            const bool sameAxes = front.size() >= 4 && sameBytes(m_tgt.rom(), at, front);
            const bool alike = alikeAt(at);
            h = hit(at, 30);
            h.changedStock = true;
            if (sameAxes && alike) h.score = agree ? 85 : 70;
            else if (alike)        h.score = agree ? 80 : 50;
            else if (sameAxes)     h.score = agree ? 70 : 50;
        }
    }
    // Unchanged axes in front of changed cells also give the place away.
    if (h.score < 80 && front.size() >= 24 && distinctive(front)) {
        QVector<qint64> places = m_tgt.find(front, 50);
        if (places.size() > 1 && below && above) {
            const qint64 lo = start + qMin(*below, *above), hi = start + qMax(*below, *above);
            places.removeIf([&](qint64 p) { return p < lo || p > hi; });
        }
        if (places.size() == 1) {
            const bool between = below && above && places[0] - start >= qMin(*below, *above)
                                                && places[0] - start <= qMax(*below, *above);
            const int score = alikeAt(places[0]) ? (between ? 85 : 75) : 55;
            if (score > h.score) {
                h = hit(places[0], score);
                h.changedStock = true;
            }
        }
    }
    return h;
}

// Address shift of the nearest map on one side of [from, to) whose data is
// distinctive and occurs exactly once in the target.
std::optional<qint64> MapLocator::neighbour(uint32_t from, qint64 to, int dir)
{
    const auto it = std::lower_bound(m_sorted.cbegin(), m_sorted.cend(), from,
        [](const MapInfo &a, uint32_t address) { return a.address < address; });
    int i = int(it - m_sorted.cbegin()) + (dir < 0 ? -1 : 0);
    for (int tried = 0; i >= 0 && i < m_sorted.size() && tried < 60; i += dir) {
        const MapInfo &n = m_sorted[i];
        // Overlapping records (the map itself, duplicates) confirm nothing.
        if (qint64(recordStart(n)) < to && qint64(n.cellDataStart()) + cellBytes(n) > qint64(from)) continue;
        ++tried;
        if (const auto d = shift(i)) return d;
    }
    return {};
}

std::optional<qint64> MapLocator::shift(int i)
{
    const auto cached = m_shifts.constFind(i);
    if (cached != m_shifts.cend()) return *cached;
    std::optional<qint64> d;
    const MapInfo &n = m_sorted[i];
    if (mapgrid::fits(m_src.rom, n)) {
        const QByteArray sig = signature(m_src.rom, n);
        if (distinctive(sig)) {
            const auto pos = m_tgt.find(sig, 2);
            if (pos.size() == 1) d = pos[0] - qint64(recordStart(n));
        }
    }
    m_shifts.insert(i, d);
    return d;
}

bool MapLocator::move(MapInfo &m, const Hit &hit)
{
    const MapInfo old = m;
    const qint64 delta = hit.address - qint64(m.address);
    m.address = uint32_t(hit.address);
    m.rawAddress = uint32_t(qint64(m.rawAddress) + delta);
    m.linkConfidence = hit.score;
    const bool x = moveAxis(m.xAxis, mapgrid::columns(m), old, delta);
    const bool y = moveAxis(m.yAxis, mapgrid::rows(m), old, delta);
    return x && y;
}

// Moves an axis reference to the target ROM; false when it cannot be found.
bool MapLocator::moveAxis(AxisInfo &a, int count, const MapInfo &m, qint64 delta)
{
    if (!a.hasPtsAddress || !a.fixedValues.isEmpty()) return true;
    const qint64 from = a.ptsAddress;
    const int bytes = count * mapgrid::cellWidth(mapgrid::axisAsMap(a, 1));
    const QByteArray data = m_src.rom.mid(from, bytes);
    if (from >= recordStart(m) && from < m.cellDataStart()) {        // moves with its map
        a.ptsAddress = uint32_t(from + delta);
        return true;
    }
    QVector<qint64> places{from + delta};
    for (int dir : {-1, +1})                                         // or with its own neighbours
        if (const auto d = neighbour(uint32_t(from), from + bytes, dir)) places.append(from + *d);
    for (qint64 p : std::as_const(places))
        if (bytes > 0 && sameBytes(m_tgt.rom(), p, data)) { a.ptsAddress = uint32_t(p); return true; }
    if (bytes >= 8) {
        const auto pos = m_tgt.find(data, 2);
        if (pos.size() == 1) { a.ptsAddress = uint32_t(pos[0]); return true; }
    }
    a.hasPtsAddress = false;
    return false;
}
