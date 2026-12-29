/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ChangeTransfer.h"
#include "mapvaluecodec.h"

#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <optional>

namespace {

using mapgrid::Grid;

int cellBytes(const MapInfo &m)
{
    return mapgrid::columns(m) * mapgrid::rows(m) * mapgrid::cellWidth(m);
}

// Bytes that identify a map: its cells, plus the axes when they sit in front.
QByteArray signature(const QByteArray &rom, const MapInfo &m)
{
    const int start = int(m.address);
    return rom.mid(start, int(m.cellDataStart()) - start + cellBytes(m));
}

// Short or nearly constant data turns up all over a ROM and proves nothing.
bool distinctive(const QByteArray &sig)
{
    if (sig.size() < 16) return false;
    QSet<char> seen;
    for (char c : sig) {
        seen.insert(c);
        if (seen.size() >= 6) return true;
    }
    return false;
}

QVector<qint64> occurrences(const QByteArray &rom, const QByteArray &sig, int limit)
{
    QVector<qint64> out;
    if (sig.isEmpty()) return out;
    for (qsizetype p = rom.indexOf(sig); p >= 0 && out.size() < limit; p = rom.indexOf(sig, p + 1))
        out.append(p);
    return out;
}

bool sameValues(const QVector<double> &a, const QVector<double> &b)
{
    if (a.size() != b.size()) return false;
    for (int i = 0; i < a.size(); ++i)
        if (std::fabs(a[i] - b[i]) > 1e-6 * qMax(std::fabs(a[i]), std::fabs(b[i]))) return false;
    return true;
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

// Finds source maps in the target by content and by their neighbours.
class Locator {
public:
    Locator(const ChangeTransfer::Side &src, const ChangeTransfer::Side &tgt)
        : m_src(src), m_tgt(tgt), m_sorted(src.maps)
    {
        std::sort(m_sorted.begin(), m_sorted.end(), [](const MapInfo &a, const MapInfo &b) {
            return a.address < b.address;
        });
    }

    struct Hit { bool found = false; qint64 address = 0; int score = 0; bool elsewhere = false,
                 copies = false, changedStock = false; };

    Hit find(const MapInfo &m)
    {
        const QByteArray sig = signature(m_src.stock, m);
        const QVector<qint64> pos = occurrences(m_tgt.stock, sig, 200);
        const std::optional<qint64> below = neighbour(m, -1), above = neighbour(m, +1);
        const bool agree = below && above && *below == *above;
        const qint64 predicted = agree ? qint64(m.address) + *below : -1;

        Hit h;
        if (agree && pos.contains(predicted))
            return {true, predicted, 100, false, false, false};
        if (pos.size() == 1) {
            h = {true, pos[0], distinctive(sig) ? 90 : 50, false, false, false};
            const qint64 delta = pos[0] - qint64(m.address);
            if ((below && *below == delta) || (above && *above == delta))
                h.score = qMax(h.score, 90);
            else if (agree)
                { h.score = 50; h.elsewhere = true; }
            return h;
        }
        if (pos.size() > 1) {
            // Several identical copies: only a neighbour can tell them apart.
            for (const auto &d : {below, above})
                if (d && pos.contains(qint64(m.address) + *d))
                    return {true, qint64(m.address) + *d, 85, false, false, false};
            return {true, pos[0], 20, false, true, false};
        }
        // The factory data itself differs between the two versions.
        if (!below && !above) return h;
        const qint64 at = agree ? predicted : qint64(m.address) + (below ? *below : *above);
        MapInfo t = m;
        t.address = uint32_t(at);
        if (at < 0 || !mapgrid::fits(m_tgt.stock, t)) return h;
        const bool sameAxes = m.mapDataOffset >= 4
            && m_tgt.stock.mid(int(at), int(m.mapDataOffset))
               == m_src.stock.mid(int(m.address), int(m.mapDataOffset));
        const bool alike = similarShape(mapgrid::load(m_src.stock, m, m_src.byteOrder),
                                        mapgrid::load(m_tgt.stock, t, m_tgt.byteOrder));
        h = {true, at, 30, false, false, true};
        if (sameAxes && alike) h.score = agree ? 85 : 70;
        else if (alike)        h.score = agree ? 80 : 50;
        else if (sameAxes)     h.score = agree ? 70 : 50;
        return h;
    }

    const ChangeTransfer::Side &m_src, &m_tgt;

private:
    // Address shift of the nearest map on one side whose data is distinctive
    // and occurs exactly once in the target.
    std::optional<qint64> neighbour(const MapInfo &m, int dir)
    {
        auto it = std::lower_bound(m_sorted.cbegin(), m_sorted.cend(), m.address,
            [](const MapInfo &a, uint32_t address) { return a.address < address; });
        int i = int(it - m_sorted.cbegin()) + (dir < 0 ? -1 : 0);
        for (int tried = 0; i >= 0 && i < m_sorted.size() && tried < 60; i += dir) {
            const MapInfo &n = m_sorted[i];
            // Overlapping records (the map itself, duplicates) confirm nothing.
            const qint64 nEnd = qint64(n.cellDataStart()) + cellBytes(n);
            const qint64 mEnd = qint64(m.cellDataStart()) + cellBytes(m);
            if (qint64(n.address) < mEnd && nEnd > qint64(m.address)) continue;
            ++tried;
            if (const auto d = shift(i)) return d;
        }
        return {};
    }
    std::optional<qint64> shift(int i)
    {
        const auto cached = m_shifts.constFind(i);
        if (cached != m_shifts.cend()) return *cached;
        std::optional<qint64> d;
        const MapInfo &n = m_sorted[i];
        if (mapgrid::fits(m_src.stock, n)) {
            const QByteArray sig = signature(m_src.stock, n);
            if (distinctive(sig)) {
                const auto pos = occurrences(m_tgt.stock, sig, 2);
                if (pos.size() == 1) d = pos[0] - qint64(n.address);
            }
        }
        m_shifts.insert(i, d);
        return d;
    }

    QVector<MapInfo> m_sorted;
    QHash<int, std::optional<qint64>> m_shifts;
};

// Moves an axis reference to the target ROM; false when it cannot be found.
bool moveAxis(AxisInfo &a, int count, const MapInfo &m, qint64 delta,
              const QByteArray &src, const QByteArray &tgt)
{
    if (!a.hasPtsAddress || !a.fixedValues.isEmpty()) return true;
    const int bytes = count * mapgrid::cellWidth(mapgrid::axisAsMap(a, 1));
    const QByteArray data = src.mid(int(a.ptsAddress), bytes);
    const qint64 shifted = qint64(a.ptsAddress) + delta;
    const bool isInline = a.ptsAddress >= m.address && a.ptsAddress < m.cellDataStart();
    if (isInline || (shifted >= 0 && tgt.mid(int(shifted), bytes) == data)) {
        a.ptsAddress = uint32_t(shifted);
        return true;
    }
    const auto pos = occurrences(tgt, data, 2);
    if (bytes >= 8 && pos.size() == 1) {
        a.ptsAddress = uint32_t(pos[0]);
        return true;
    }
    a.hasPtsAddress = false;
    return false;
}

} // namespace

QVector<MapInfo> ChangeTransfer::editedMaps(const Side &s)
{
    QVector<MapInfo> out;
    if (s.stock.size() != s.current.size()) return out;
    QSet<QPair<uint32_t, int>> seen;
    for (const MapInfo &m : s.maps) {
        if (!mapgrid::fits(s.stock, m)) continue;
        const int start = int(m.cellDataStart()), bytes = cellBytes(m);
        if (std::equal(s.stock.cbegin() + start, s.stock.cbegin() + start + bytes,
                       s.current.cbegin() + start)) continue;
        const auto key = qMakePair(uint32_t(start), bytes);
        if (seen.contains(key)) continue;
        seen.insert(key);
        out.append(m);
    }
    return out;
}

QVector<ChangeTransfer::Item> ChangeTransfer::locate(const Side &src, const Side &tgt)
{
    QVector<Item> items;
    QHash<QString, QVector<int>> byName;
    for (int i = 0; i < tgt.maps.size(); ++i) byName[tgt.maps[i].name].append(i);
    Locator locator(src, tgt);

    for (const MapInfo &m : editedMaps(src)) {
        Item it;
        it.source = it.target = m;

        // The target project knows this map from its own definition file.
        const QVector<int> named = m.name.isEmpty() ? QVector<int>() : byName.value(m.name);
        if (named.size() == 1 && tgt.maps[named[0]].linkConfidence == 0
            && mapgrid::fits(tgt.stock, tgt.maps[named[0]])) {
            it.target  = tgt.maps[named[0]];
            it.located = true;
            it.score   = 100;
            const QString su = m.hasScaling ? m.scaling.unit : QString();
            const QString tu = it.target.hasScaling ? it.target.scaling.unit : QString();
            if (su != tu) {
                it.score = 60;
                it.placeNotes << tr("Different unit in the target (%1 / %2)").arg(su, tu);
            }
            items.append(it);
            continue;
        }

        const Locator::Hit hit = locator.find(m);
        if (!hit.found) {
            it.problem = tr("Not found in the target ROM");
            items.append(it);
            continue;
        }
        const qint64 delta = hit.address - qint64(m.address);
        it.located = true;
        it.score = hit.score;
        it.target.address = uint32_t(hit.address);
        it.target.rawAddress = uint32_t(qint64(m.rawAddress) + delta);
        if (hit.copies)    it.placeNotes << tr("Several identical copies exist; the right one is not certain");
        if (hit.elsewhere) it.placeNotes << tr("Found at a different place than its neighbours");
        if (hit.changedStock)
            it.placeNotes << tr("The factory values differ; the place follows from the neighbouring maps");
        const bool axes = moveAxis(it.target.xAxis, mapgrid::columns(m), m, delta, src.stock, tgt.stock)
                        & moveAxis(it.target.yAxis, mapgrid::rows(m), m, delta, src.stock, tgt.stock);
        if (!axes) {
            it.score = qMin(it.score, 70);
            it.placeNotes << tr("The axis was not found in the target, equal breakpoints are assumed");
        }
        it.target.linkConfidence = it.score;
        items.append(it);
    }

    // Two source maps on one target address: at least one of them is wrong.
    QHash<uint32_t, int> uses;
    for (const Item &it : items) if (it.located) ++uses[it.target.cellDataStart()];
    for (Item &it : items)
        if (it.located && uses.value(it.target.cellDataStart()) > 1) {
            it.score = qMin(it.score, 30);
            it.placeNotes << tr("Another map was matched to the same address");
        }
    return items;
}

void ChangeTransfer::fill(Item &it, const Side &src, const Side &tgt, Mode mode)
{
    it.patches.clear();
    it.valueNotes.clear();
    it.before = it.after = {};
    it.changed = it.clamped = it.skipped = 0;
    it.recommended = false;
    if (!it.located) return;
    it.problem.clear();

    const int sc = mapgrid::columns(it.source), sr = mapgrid::rows(it.source);
    const int tc = mapgrid::columns(it.target), trw = mapgrid::rows(it.target);
    const Grid stock = mapgrid::load(src.stock, it.source, src.byteOrder);
    const Grid tuned = mapgrid::load(src.current, it.source, src.byteOrder);
    const Grid base  = mapgrid::load(tgt.stock, it.target, tgt.byteOrder);
    it.before = it.after = mapgrid::load(tgt.current, it.target, tgt.byteOrder);
    if (!stock.isValid() || !tuned.isValid() || !base.isValid() || !it.before.isValid()) {
        it.problem = tr("The map lies outside the ROM or is too large");
        return;
    }

    // Breakpoints before and after tuning, and in the target.
    struct Axes { QVector<double> stock, tuned, target; bool same = false; };
    auto axes = [&](const AxisInfo &s, const AxisInfo &t, int sn, int tn) {
        Axes a;
        a.stock  = mapgrid::axisValues(src.stock, s, sn, src.byteOrder);
        a.tuned  = mapgrid::axisValues(src.current, s, sn, src.byteOrder);
        a.target = mapgrid::axisValues(tgt.current, t, tn, tgt.byteOrder);
        // Without breakpoints on one side only the position can be compared.
        const bool known = !a.stock.isEmpty() && !a.target.isEmpty();
        a.same = sn == tn && sameValues(a.stock, a.tuned)
                 && (!known || sameValues(a.stock, a.target));
        return a;
    };
    const Axes x = axes(it.source.xAxis, it.target.xAxis, sc, tc);
    const Axes y = axes(it.source.yAxis, it.target.yAxis, sr, trw);
    const bool sameGrid = x.same && y.same;
    if (!sameGrid) {
        auto ok = [](const Axes &a, int sn, int tn) {
            return (sn == 1 && tn == 1) || a.same
                || (mapgrid::direction(a.stock) && mapgrid::direction(a.tuned)
                    && mapgrid::direction(a.target));
        };
        if (!ok(x, sc, tc) || !ok(y, sr, trw)) {
            it.problem = tr("Size or breakpoints differ and cannot be converted");
            return;
        }
        it.valueNotes << tr("Breakpoints differ; the change is interpolated onto the target axis");
    }
    auto at = [&](const Grid &g, const QVector<double> &gx, const QVector<double> &gy, int r, int c) {
        if (sameGrid) return g.at(r, c);
        // An axis that is the same on both sides may have no values at all.
        QVector<double> ix, iy;
        double px = c, py = r;
        if (x.same) for (int i = 0; i < sc; ++i) ix << i; else px = x.target[c];
        if (y.same) for (int i = 0; i < sr; ++i) iy << i; else py = y.target[r];
        return mapgrid::lookup(g, x.same ? ix : gx, y.same ? iy : gy, px, py);
    };

    bool targetEdited = false;
    for (int r = 0; r < trw; ++r) {
        for (int c = 0; c < tc; ++c) {
            const int off = int(mapgrid::cellOffset(it.target, r, c));
            const int width = mapgrid::cellWidth(it.target);
            const QByteArray cur = tgt.current.mid(off, width);
            if (cur != tgt.stock.mid(off, width)) targetEdited = true;

            const double s = at(stock, x.stock, y.stock, r, c);
            const double t = at(tuned, x.tuned, y.tuned, r, c);
            const double b = base.at(r, c);
            if (!std::isfinite(s) || !std::isfinite(t)) { ++it.skipped; continue; }
            // Interpolated values carry rounding noise; plain cells compare exactly.
            const double noise = sameGrid ? 0.0 : 1e-9 * qMax(std::fabs(s), std::fabs(t));
            if (std::fabs(t - s) <= noise) continue;                 // not tuned
            double v = t;
            if (mode != Mode::Absolute) {
                if (!std::isfinite(b)) { ++it.skipped; continue; }
                v = (mode == Mode::Percent && s != 0.0) ? b * (t / s) : b + (t - s);
            }
            const CodecResult enc = MapValueCodec::physicalToBytes(v, it.target, tgt.byteOrder);
            if (!enc.isUsable()) { ++it.skipped; continue; }
            if (enc.needsConfirmation()) ++it.clamped;
            it.after.at(r, c) =
                MapValueCodec::decode(enc.rawBytes, 0, it.target, tgt.byteOrder).physicalValue;
            if (enc.rawBytes == cur) continue;
            it.patches.append({off, enc.rawBytes});
            ++it.changed;
        }
    }
    if (targetEdited) it.valueNotes << tr("This map has already been edited in the target");
    if (it.clamped)   it.valueNotes << tr("%1 cells hit the limit of the data type").arg(it.clamped);
    if (!it.changed && !it.skipped) it.valueNotes << tr("The target already has these values");
    it.recommended = it.score >= kSafeScore && it.valueNotes.isEmpty() && it.changed > 0;
}
