/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ChangeTransfer.h"
#include "MapLocator.h"
#include "mapvaluecodec.h"

#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <optional>

namespace {

using mapgrid::Grid;

bool sameValues(const QVector<double> &a, const QVector<double> &b)
{
    if (a.size() != b.size()) return false;
    for (int i = 0; i < a.size(); ++i)
        if (std::fabs(a[i] - b[i]) > 1e-6 * qMax(std::fabs(a[i]), std::fabs(b[i]))) return false;
    return true;
}

} // namespace

QVector<MapInfo> ChangeTransfer::editedMaps(const Side &s)
{
    QVector<MapInfo> out;
    if (s.stock.size() != s.current.size()) return out;
    QSet<QPair<uint32_t, int>> seen;
    for (const MapInfo &m : s.maps) {
        if (!mapgrid::fits(s.stock, m)) continue;
        const int start = int(m.cellDataStart()), bytes = MapLocator::cellBytes(m);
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
    const RomIndex index(tgt.stock);
    MapLocator locator({src.stock, src.byteOrder}, src.maps, index, tgt.byteOrder);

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

        const MapLocator::Hit hit = locator.find(m);
        if (!hit.found) {
            it.problem = tr("Not found in the target ROM");
            items.append(it);
            continue;
        }
        it.located = true;
        it.score = hit.score;
        if (hit.copies)    it.placeNotes << tr("Several identical copies exist; the right one is not certain");
        if (hit.elsewhere) it.placeNotes << tr("Found at a different place than its neighbours");
        if (hit.changedStock)
            it.placeNotes << tr("The factory values differ; the place follows from the neighbouring maps");
        const bool axes = locator.move(it.target, hit);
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
